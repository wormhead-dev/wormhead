// SPDX-License-Identifier: GPL-3.0-or-later
#include <release_check.hh>

#include <release_json.hh>
#include <release_version.hh>
#include <update_url.hh>

#include <wh/network/endpoint.hh>
#include <wh/network/name_lookup.hh>

#include <atomic>
#include <chrono>  // NOLINT(portability-restrict-system-includes): the whole check's time limit
#include <cpr/cpr.h>
#include <cstddef>
#include <cstdint>
#include <curl/curl.h>
#include <exception>
#include <expected>
#include <format>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <thread>  // NOLINT(portability-restrict-system-includes): waiting for a lookup while watching the stop
#include <utility>
#include <vector>

namespace wh::update {

namespace {

// How much of GitHub's answer is kept: the release object is a few thousand
// bytes, and anything far larger isn't read.
constexpr std::size_t MOST_ANSWER_BYTES = std::size_t{256} * 1024;
constexpr std::int64_t CONNECT_TIMEOUT_MS = 4000;
constexpr int MOST_REDIRECTS = 3;
// How long the check waits, for a lookup or for the network, before it looks
// at the stop again.
constexpr int STEP_MS = 10;

constexpr std::string_view CANCELLED = "the update check was cancelled";
constexpr std::string_view TIMED_OUT = "the update check timed out";

using Deadline = std::chrono::steady_clock::time_point;

std::int64_t remaining_ms(Deadline deadline) {
    const auto now = std::chrono::steady_clock::now();
    if (now >= deadline) {
        return 0;
    }
    return std::chrono::duration_cast<std::chrono::milliseconds>(deadline - now).count();
}

bool cancelled(const ReleaseCheckOptions& options) {
    return options.cancelled && options.cancelled->load(std::memory_order_acquire);
}

// The system's lookup. It runs on a thread nothing waits for, so a check
// that gives up on a slow lookup leaves it to end by itself.
HostLookup system_lookup(std::string_view host) {
    return [lookup = network::NameLookup(std::string(host))]() -> std::optional<std::vector<std::uint32_t>> {
        if (!lookup.done()) {
            return std::nullopt;
        }
        return lookup.addresses();
    };
}

// The addresses the request to `url` connects to, written as curl reads a
// host's addresses: "192.0.2.7,192.0.2.8". curl tries them in turn.
std::expected<std::string, std::string> host_addresses(const UpdateUrl& url, const ReleaseCheckOptions& options,
                                                       Deadline deadline) {
    if (const std::optional<std::uint32_t> written = network::written_address(url.host); written) {
        return network::address_text(*written);
    }
    const HostLookup lookup = options.start_lookup ? options.start_lookup(url.host) : system_lookup(url.host);
    std::optional<std::vector<std::uint32_t>> found = lookup();
    while (!found) {
        if (cancelled(options)) {
            return std::unexpected(std::string(CANCELLED));
        }
        if (std::chrono::steady_clock::now() >= deadline) {
            return std::unexpected(std::string(TIMED_OUT));
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(STEP_MS));
        found = lookup();
    }
    if (found->empty()) {
        return std::unexpected("the release host doesn't resolve");
    }
    std::string list;
    for (const std::uint32_t address : *found) {
        if (!list.empty()) {
            list += ',';
        }
        list += network::address_text(address);
    }
    return list;
}

// curl's multi handle with the one request on it. It lets the request be
// driven in steps, where curl's own call would hold the thread to its end.
struct Stepped {
    explicit Stepped(CURL* request) : multi(curl_multi_init()), easy(request) {
        // A handle curl couldn't make or add shows below, as a request with
        // no result.
        curl_multi_add_handle(multi, easy);
    }

    Stepped(const Stepped&) = delete;
    Stepped(Stepped&&) = delete;
    Stepped& operator=(const Stepped&) = delete;
    Stepped& operator=(Stepped&&) = delete;

    ~Stepped() {
        curl_multi_remove_handle(multi, easy);
        curl_multi_cleanup(multi);
    }

    CURLM* multi;
    CURL* easy;
};

// Drives the request on `easy` to its end, STEP_MS at a time, and looks at
// the stop between the steps. curl's own call looks only once a connection
// is made, so a server that never answers one would hold a quit up for
// seconds. curl's result; none when the check was stopped.
std::optional<CURLcode> perform(CURL* easy, const ReleaseCheckOptions& options) {
    const Stepped stepped(easy);
    for (int running = 1; running > 0;) {
        if (cancelled(options)) {
            return std::nullopt;
        }
        if (curl_multi_perform(stepped.multi, &running) != CURLM_OK) {
            break;
        }
        if (running > 0) {
            curl_multi_poll(stepped.multi, nullptr, 0, STEP_MS, nullptr);
        }
    }
    int more = 0;
    const CURLMsg* const done = curl_multi_info_read(stepped.multi, &more);
    // NOLINTNEXTLINE(cppcoreguidelines-pro-type-union-access): curl gives a finished request's result in a union
    return done != nullptr ? done->data.result : CURLE_FAILED_INIT;
}

struct HttpAnswer {
    long status = 0;
    // Where a redirect leads; empty without a Location header.
    std::string location{};
    std::string body{};
};

// One GET of `url` at `addresses`, given `remaining` milliseconds.
std::expected<HttpAnswer, std::string> get(const UpdateUrl& url, const std::string& addresses, std::int64_t remaining,
                                           const ReleaseCheckOptions& options) {
    const std::int64_t connect = remaining < CONNECT_TIMEOUT_MS ? remaining : CONNECT_TIMEOUT_MS;
    cpr::Session session;
    session.SetUrl(cpr::Url{url.url});
    session.SetHeader(cpr::Header{{"Accept", "application/vnd.github+json"}});
    session.SetUserAgent(cpr::UserAgent{"WORMHEAD"});
    session.SetConnectTimeout(cpr::ConnectTimeout{static_cast<std::int32_t>(connect)});
    session.SetTimeout(cpr::Timeout{static_cast<std::int32_t>(remaining)});
    // Redirects are followed here, one request each, so each address is
    // checked and its host looked up as the first one was.
    session.SetRedirect(cpr::Redirect{false});
    session.SetResolve(cpr::Resolve{url.host, addresses, std::set<std::uint16_t>{url.port}});
    // No proxy, whatever the environment names: the host is looked up here
    // and curl connects to those addresses. Through a proxy curl would look
    // the proxy's own name up, which nothing here can time or cancel.
    session.SetProxies(cpr::Proxies{{"no_proxy", "*"}});
    session.PrepareGet();
    CURL* const easy = session.GetCurlHolder()->handle;
    // curl itself ends an answer that is larger, whether or not the server
    // said how long it would be, and CPR collects what curl reads.
    // NOLINTNEXTLINE(cppcoreguidelines-pro-type-vararg): curl takes an option's value through a variadic call
    curl_easy_setopt(easy, CURLOPT_MAXFILESIZE_LARGE, static_cast<curl_off_t>(MOST_ANSWER_BYTES));
    // On Windows the system asks whether the server's certificate was
    // revoked, and curl refuses the server when that can't be asked: the
    // revocation server is out of reach, or an antivirus reads the
    // connection. Taken as not revoked, such a certificate still passes
    // every other check, and one that is revoked is still refused. The
    // other option is CPR's own, which this call would otherwise clear.
    // NOLINTNEXTLINE(cppcoreguidelines-pro-type-vararg): curl takes an option's value through a variadic call
    curl_easy_setopt(easy, CURLOPT_SSL_OPTIONS, CURLSSLOPT_NATIVE_CA | CURLSSLOPT_REVOKE_BEST_EFFORT);
    const std::optional<CURLcode> result = perform(easy, options);
    if (!result) {
        return std::unexpected(std::string(CANCELLED));
    }
    cpr::Response response = session.Complete(*result);
    if (*result == CURLE_FILESIZE_EXCEEDED) {
        return std::unexpected("GitHub's answer is too large");
    }
    if (*result == CURLE_OPERATION_TIMEDOUT) {
        return std::unexpected(std::string(TIMED_OUT));
    }
    if (*result != CURLE_OK) {
        // curl's own number for what went wrong, the one its documents list.
        return std::unexpected(std::format("curl error {}: {}", static_cast<int>(*result), response.error.message));
    }
    HttpAnswer answer{.status = response.status_code, .location = {}, .body = std::move(response.text)};
    if (const auto location = response.header.find("Location"); location != response.header.end()) {
        answer.location = location->second;
    }
    return answer;
}

ReleaseAnswer newer_than(std::string_view current, std::string_view answer) {
    std::optional<std::string> latest = latest_release_tag(answer);
    if (!latest) {
        return std::unexpected("GitHub's answer names no release version");
    }
    if (!release_version(current)) {
        return std::unexpected(std::format("this build's version {} doesn't read", current));
    }
    if (!newer_release(current, *latest)) {
        return std::nullopt;
    }
    return latest;
}

ReleaseAnswer ask(std::string_view url, std::string_view current, const ReleaseCheckOptions& options) {
    std::optional<UpdateUrl> address = parse_update_url(url);
    if (!address) {
        return std::unexpected("the release address doesn't read");
    }
    if (!may_ask(*address)) {
        return std::unexpected("the release address isn't HTTPS");
    }

    const Deadline deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(options.time_limit_ms);
    for (int redirects = 0;; ++redirects) {
        const std::expected<std::string, std::string> addresses = host_addresses(*address, options, deadline);
        if (!addresses) {
            return std::unexpected(addresses.error());
        }
        const std::int64_t remaining = remaining_ms(deadline);
        if (remaining <= 0) {
            return std::unexpected(std::string(TIMED_OUT));
        }
        const std::expected<HttpAnswer, std::string> answer = get(*address, *addresses, remaining, options);
        if (!answer) {
            return std::unexpected(answer.error());
        }
        if (answer->status >= 200 && answer->status < 300) {
            return newer_than(current, answer->body);
        }
        if (answer->status < 300 || answer->status >= 400 || answer->location.empty()) {
            return std::unexpected(std::format("GitHub answered {}", answer->status));
        }
        if (redirects == MOST_REDIRECTS) {
            return std::unexpected("GitHub redirected too many times");
        }
        std::optional<UpdateUrl> next = resolve_update_location(*address, answer->location);
        if (!next) {
            return std::unexpected("the redirect doesn't read");
        }
        if (!may_follow(*address, *next)) {
            return std::unexpected("the redirect leaves HTTPS or this machine");
        }
        address = std::move(next);
    }
}

}  // namespace

ReleaseAnswer check_release(std::string_view url, std::string_view current, const ReleaseCheckOptions& options) {
    // CPR, curl's wrapper, and a lookup of the caller's may throw.
    try {
        return ask(url, current, options);
    } catch (const std::exception& error) {
        return std::unexpected(std::format("the update check failed: {}", error.what()));
    }
}

}  // namespace wh::update

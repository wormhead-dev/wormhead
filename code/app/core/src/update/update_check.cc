// SPDX-License-Identifier: GPL-3.0-or-later
#include <update/update_check.hh>

#include <update/release_json.hh>
#include <update/update_url.hh>

#include <wh/network/endpoint.hh>
#include <wh/network/name_lookup.hh>

#include <array>
#include <atomic>
#include <chrono>  // NOLINT(portability-restrict-system-includes): the whole exchange's deadline
#include <cpr/cpr.h>
#include <cstddef>
#include <cstdint>
#include <exception>
#include <format>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <thread>  // NOLINT(portability-restrict-system-includes): waiting for a lookup while checking cancellation
#include <utility>

namespace wh::app {

namespace {

// How much of GitHub's answer is kept: the release object is a few thousand
// bytes, and anything far larger isn't read.
constexpr std::size_t MOST_ANSWER_BYTES = std::size_t{256} * 1024;
constexpr long CONNECT_TIMEOUT_MS = 4000;
constexpr long TOTAL_TIMEOUT_MS = 6000;
constexpr long MOST_REDIRECTS = 3;
constexpr auto LOOKUP_WAIT = std::chrono::milliseconds(10);

// A number without a leading zero, as ReadVersion.cmake takes one.
bool numeric_part(std::string_view part) {
    if (part.empty() || (part.size() > 1 && part.front() == '0')) {
        return false;
    }
    for (const char digit : part) {
        if (digit < '0' || digit > '9') {
            return false;
        }
    }
    return true;
}

bool numeric_less(const std::string& left, const std::string& right) {
    if (left.size() != right.size()) {
        return left.size() < right.size();
    }
    return left < right;
}

std::string lower_ascii(std::string_view text) {
    std::string result;
    result.reserve(text.size());
    for (const char c : text) {
        result.push_back(c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c);
    }
    return result;
}

long remaining_ms(std::chrono::steady_clock::time_point deadline) {
    const auto now = std::chrono::steady_clock::now();
    if (now >= deadline) {
        return 0;
    }
    return static_cast<long>(std::chrono::duration_cast<std::chrono::milliseconds>(deadline - now).count());
}

enum class Resolved {
    OK,
    CANCELLED,
    TIMED_OUT,
    UNKNOWN
};

struct Resolution {
    Resolved outcome = Resolved::UNKNOWN;
    std::string address;
};

Resolution resolve_host(const UpdateUrl& url, const std::atomic<bool>* cancelled,
                        std::chrono::steady_clock::time_point deadline) {
    if (const std::optional<std::uint32_t> literal = network::written_address(url.host); literal) {
        return {.outcome = Resolved::OK, .address = network::address_text(*literal)};
    }
    network::NameLookup lookup(std::string(url.host));
    while (!lookup.done()) {
        if (cancelled != nullptr && cancelled->load(std::memory_order_acquire)) {
            return {.outcome = Resolved::CANCELLED};
        }
        if (std::chrono::steady_clock::now() >= deadline) {
            return {.outcome = Resolved::TIMED_OUT};
        }
        std::this_thread::sleep_for(LOOKUP_WAIT);
    }
    if (lookup.addresses().empty()) {
        return {.outcome = Resolved::UNKNOWN};
    }
    return {.outcome = Resolved::OK, .address = network::address_text(lookup.addresses().front())};
}

}  // namespace

bool ReleaseVersion::operator<(const ReleaseVersion& other) const {
    if (major != other.major) {
        return numeric_less(major, other.major);
    }
    if (minor != other.minor) {
        return numeric_less(minor, other.minor);
    }
    return numeric_less(patch, other.patch);
}

std::optional<ReleaseVersion> release_version(std::string_view tag) {
    if (!tag.empty() && tag.front() == 'v') {
        tag.remove_prefix(1);
    }
    std::array<std::string_view, 3> parts{};
    std::size_t start = 0;
    for (std::size_t i = 0; i < parts.size(); ++i) {
        const std::size_t dot = tag.find('.', start);
        const bool last = i == parts.size() - 1;
        if (last != (dot == std::string_view::npos)) {
            return std::nullopt;
        }
        const std::string_view part = tag.substr(start, dot == std::string_view::npos ? dot : dot - start);
        if (!numeric_part(part)) {
            return std::nullopt;
        }
        parts[i] = part;
        if (last) {
            break;
        }
        start = dot + 1;
    }
    return ReleaseVersion{
        .major = std::string(parts[0]), .minor = std::string(parts[1]), .patch = std::string(parts[2])};
}

bool newer_release(std::string_view current, std::string_view latest) {
    const std::optional<ReleaseVersion> now = release_version(current);
    const std::optional<ReleaseVersion> next = release_version(latest);
    return now && next && *now < *next;
}

std::optional<std::string> latest_release_tag(std::string_view json) {
    const std::optional<std::string> tag = json_top_level_string(json, "tag_name");
    if (!tag || tag->size() < 2 || tag->front() != 'v') {
        return std::nullopt;
    }
    const std::optional<ReleaseVersion> version = release_version(*tag);
    if (!version) {
        return std::nullopt;
    }
    return std::format("{}.{}.{}", version->major, version->minor, version->patch);
}

UpdateOutcome check_release(std::string_view url, std::string_view current,
                            const std::shared_ptr<std::atomic<bool>>& cancelled) {
    const std::optional<UpdateUrl> first = parse_update_url(url);
    if (!first) {
        return {.error = "the release address doesn't read"};
    }
    const bool loopback_test = loopback_http_url(*first);
    if (!loopback_test && first->scheme != "https") {
        return {.error = "the release address isn't HTTPS"};
    }

    const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(TOTAL_TIMEOUT_MS);
    std::string current_url(url);
    long redirects = 0;
    while (true) {
        const std::optional<UpdateUrl> parsed = parse_update_url(current_url);
        if (!parsed) {
            return {.error = "the release address doesn't read"};
        }
        if (loopback_test) {
            if (parsed->scheme != "http" || !loopback_http_url(*parsed)) {
                return {.error = "the release address isn't a loopback HTTP address"};
            }
        } else if (parsed->scheme != "https") {
            return {.error = "the release address isn't HTTPS"};
        }

        const Resolution resolution = resolve_host(*parsed, cancelled.get(), deadline);
        if (resolution.outcome != Resolved::OK) {
            switch (resolution.outcome) {
            case Resolved::CANCELLED:
                return {.error = "the update check was cancelled"};
            case Resolved::TIMED_OUT:
                return {.error = "the update check timed out"};
            case Resolved::UNKNOWN:
                return {.error = "the release host doesn't resolve"};
            case Resolved::OK:
                break;
            }
        }
        const long remaining = remaining_ms(deadline);
        if (remaining <= 0) {
            return {.error = "the update check timed out"};
        }
        const long connect = remaining < CONNECT_TIMEOUT_MS ? remaining : CONNECT_TIMEOUT_MS;

        std::string body;
        bool too_large = false;
        cpr::Session session;
        session.SetUrl(cpr::Url{current_url});
        session.SetHeader(cpr::Header{{"Accept", "application/vnd.github+json"}});
        session.SetUserAgent(cpr::UserAgent{"WORMHEAD"});
        session.SetConnectTimeout(cpr::ConnectTimeout{static_cast<std::int32_t>(connect)});
        session.SetTimeout(cpr::Timeout{static_cast<std::int32_t>(remaining)});
        session.SetRedirect(cpr::Redirect{false});
        session.SetResolve(cpr::Resolve{parsed->host, resolution.address, std::set<std::uint16_t>{parsed->port}});
        session.SetWriteCallback(cpr::WriteCallback([&body, &too_large](std::string_view data, std::intptr_t) {
            if (data.size() > MOST_ANSWER_BYTES - body.size()) {
                too_large = true;
                return false;
            }
            body.append(data);
            return true;
        }));
        if (loopback_test) {
            session.SetProxies(cpr::Proxies{{"no_proxy", "*"}});
        }
        if (cancelled) {
            session.SetCancellationParam(cancelled);
        }
        const cpr::Response response = session.Get();
        if (cancelled && cancelled->load(std::memory_order_acquire)) {
            return {.error = "the update check was cancelled"};
        }
        if (too_large) {
            return {.error = "GitHub's answer is too large"};
        }
        if (response.error) {
            if (response.error.code == cpr::ErrorCode::OPERATION_TIMEDOUT) {
                return {.error = "the update check timed out"};
            }
            return {.error = response.error.message.empty()
                                 ? std::format("curl error {}", static_cast<int>(response.error.code))
                                 : response.error.message};
        }
        if (response.status_code >= 300 && response.status_code < 400) {
            const auto location = response.header.find("Location");
            if (location == response.header.end() || location->second.empty()) {
                return {.error = std::format("GitHub answered {}", response.status_code)};
            }
            if (redirects >= MOST_REDIRECTS) {
                return {.error = "GitHub redirected too many times"};
            }
            ++redirects;
            const std::optional<std::string> next = resolve_update_location(*parsed, location->second);
            if (!next) {
                return {.error = "the redirect doesn't read"};
            }
            current_url = *next;
            continue;
        }
        if (response.status_code < 200 || response.status_code >= 300) {
            return {.error = std::format("GitHub answered {}", response.status_code)};
        }

        const std::optional<std::string> latest = latest_release_tag(body);
        if (!latest) {
            return {.error = "GitHub's answer names no release version"};
        }
        if (!release_version(current)) {
            return {.error = std::format("this build's version {} doesn't read", current)};
        }
        if (!newer_release(current, *latest)) {
            return {};
        }
        return {.available = true, .latest = *latest};
    }
}

UpdateCheck::~UpdateCheck() { cancel(); }

void UpdateCheck::start(std::string_view url, std::string_view current) {
    cancel();
    immediate_.reset();
    if (url.empty()) {
        return;
    }
    cancelled_ = std::make_shared<std::atomic<bool>>(false);
    try {
        work_.emplace([address = std::string(url), now = std::string(current), flag = cancelled_] {
            return check_release(address, now, flag);
        });
    } catch (const std::exception& error) {
        cancelled_.reset();
        immediate_ = UpdateOutcome{.error = error.what()};
    } catch (...) {
        cancelled_.reset();
        immediate_ = UpdateOutcome{.error = "the update check didn't start"};
    }
}

void UpdateCheck::cancel() {
    if (cancelled_) {
        cancelled_->store(true, std::memory_order_release);
    }
    work_.reset();
    cancelled_.reset();
}

std::optional<UpdateOutcome> UpdateCheck::follow() {
    if (!work_) {
        if (immediate_) {
            UpdateOutcome outcome = std::move(*immediate_);
            immediate_.reset();
            return outcome;
        }
        return std::nullopt;
    }
    if (!work_->done()) {
        return std::nullopt;
    }
    UpdateOutcome outcome;
    try {
        outcome = work_->take();
    } catch (const std::exception& error) {
        outcome = UpdateOutcome{.error = error.what()};
    } catch (...) {
        outcome = UpdateOutcome{.error = "the release check failed"};
    }
    work_.reset();
    cancelled_.reset();
    return outcome;
}

}  // namespace wh::app

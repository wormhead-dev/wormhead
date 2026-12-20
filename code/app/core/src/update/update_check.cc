// SPDX-License-Identifier: GPL-3.0-or-later
#include <update/update_check.hh>

#include <update/release_json.hh>
#include <update/update_url.hh>

#include <wh/network/endpoint.hh>
#include <wh/network/name_lookup.hh>

#include <array>
#include <atomic>
#include <charconv>
#include <chrono>  // NOLINT(portability-restrict-system-includes): the whole exchange's deadline
#include <cstddef>
#include <curl/curl.h>
#include <exception>
#include <format>
#include <memory>
#include <optional>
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

struct Answer {
    std::string body;
    std::string location;
    bool too_large = false;
};

std::size_t collect(char* bytes, std::size_t size, std::size_t count, void* data) {
    auto& answer = *static_cast<Answer*>(data);
    if (size != 0 && count > MOST_ANSWER_BYTES / size) {
        answer.too_large = true;
        return 0;
    }
    const std::size_t length = size * count;
    if (answer.body.size() + length > MOST_ANSWER_BYTES) {
        answer.too_large = true;
        return 0;
    }
    answer.body.append(bytes, length);
    return length;
}

std::size_t collect_header(char* bytes, std::size_t size, std::size_t count, void* data) {
    auto& answer = *static_cast<Answer*>(data);
    if (size != 0 && count > MOST_ANSWER_BYTES / size) {
        return 0;
    }
    const std::size_t length = size * count;
    const std::string_view line(bytes, length);
    const std::size_t colon = line.find(':');
    if (colon == std::string_view::npos || lower_ascii(line.substr(0, colon)) != "location") {
        return length;
    }
    std::string_view value = line.substr(colon + 1);
    while (!value.empty() && (value.front() == ' ' || value.front() == '\t')) {
        value.remove_prefix(1);
    }
    while (!value.empty() &&
           (value.back() == ' ' || value.back() == '\t' || value.back() == '\r' || value.back() == '\n')) {
        value.remove_suffix(1);
    }
    answer.location = std::string(value);
    return length;
}

int abort_when_cancelled(void* data, curl_off_t, curl_off_t, curl_off_t, curl_off_t) {
    auto* cancelled = static_cast<std::atomic<bool>*>(data);
    return cancelled != nullptr && cancelled->load(std::memory_order_acquire) ? 1 : 0;
}

template <typename Value>
bool curl_set(CURL* curl, CURLoption option, Value value) {
    // NOLINTNEXTLINE(cppcoreguidelines-pro-type-vararg): curl takes options by varargs
    return curl_easy_setopt(curl, option, value) == CURLE_OK;
}

struct CurlEasy {
    explicit CurlEasy(CURL* handle) : handle(handle) {}

    CurlEasy(const CurlEasy&) = delete;
    CurlEasy(CurlEasy&&) = delete;
    CurlEasy& operator=(const CurlEasy&) = delete;
    CurlEasy& operator=(CurlEasy&&) = delete;

    ~CurlEasy() {
        if (handle != nullptr) {
            curl_easy_cleanup(handle);
        }
    }

    CURL* handle;
};

struct CurlHeaders {
    CurlHeaders() = default;
    CurlHeaders(const CurlHeaders&) = delete;
    CurlHeaders(CurlHeaders&&) = delete;
    CurlHeaders& operator=(const CurlHeaders&) = delete;
    CurlHeaders& operator=(CurlHeaders&&) = delete;

    ~CurlHeaders() {
        if (list != nullptr) {
            curl_slist_free_all(list);
        }
    }

    bool reset(curl_slist* next) {
        if (list != nullptr) {
            curl_slist_free_all(list);
        }
        list = next;
        return list != nullptr;
    }

    curl_slist* list = nullptr;
};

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

UpdateOutcome check_release(std::string_view url, std::string_view current, std::atomic<bool>* cancelled) {
    const std::optional<UpdateUrl> first = parse_update_url(url);
    if (!first) {
        return {.error = "the release address doesn't read"};
    }
    const bool loopback_test = loopback_http_url(*first);
    if (!loopback_test && first->scheme != "https") {
        return {.error = "the release address isn't HTTPS"};
    }

    static const bool CURL_STARTED = [] { return curl_global_init(CURL_GLOBAL_DEFAULT) == CURLE_OK; }();
    if (!CURL_STARTED) {
        return {.error = "curl doesn't start"};
    }
    CurlEasy curl(curl_easy_init());
    if (curl.handle == nullptr) {
        return {.error = "curl doesn't start"};
    }

    Answer answer;
    const std::string agent = "WORMHEAD";
    CurlHeaders headers;
    if (!headers.reset(curl_slist_append(nullptr, "Accept: application/vnd.github+json"))) {
        return {.error = "curl doesn't start"};
    }

    bool configured = curl_set(curl.handle, CURLOPT_USERAGENT, agent.c_str()) &&
                      curl_set(curl.handle, CURLOPT_HTTPHEADER, headers.list) &&
                      curl_set(curl.handle, CURLOPT_NOSIGNAL, 1L) && curl_set(curl.handle, CURLOPT_FAILONERROR, 1L) &&
                      curl_set(curl.handle, CURLOPT_PROTOCOLS_STR, loopback_test ? "http" : "https") &&
                      curl_set(curl.handle, CURLOPT_WRITEFUNCTION, collect) &&
                      curl_set(curl.handle, CURLOPT_WRITEDATA, &answer) &&
                      curl_set(curl.handle, CURLOPT_HEADERFUNCTION, collect_header) &&
                      curl_set(curl.handle, CURLOPT_HEADERDATA, &answer);
    if (loopback_test) {
        configured = configured && curl_set(curl.handle, CURLOPT_NOPROXY, "*");
    }
    if (cancelled != nullptr) {
        configured = configured && curl_set(curl.handle, CURLOPT_NOPROGRESS, 0L) &&
                     curl_set(curl.handle, CURLOPT_XFERINFOFUNCTION, abort_when_cancelled) &&
                     curl_set(curl.handle, CURLOPT_XFERINFODATA, cancelled);
    }
    if (!configured) {
        return {.error = "curl didn't take its settings"};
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

        const Resolution resolution = resolve_host(*parsed, cancelled, deadline);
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
        const std::string entry = std::format("{}:{}:{}", parsed->host, parsed->port, resolution.address);
        CurlHeaders resolve;
        if (!resolve.reset(curl_slist_append(nullptr, entry.c_str()))) {
            return {.error = "curl doesn't start"};
        }
        answer = Answer{};
        if (!curl_set(curl.handle, CURLOPT_URL, current_url.c_str()) ||
            !curl_set(curl.handle, CURLOPT_RESOLVE, resolve.list) ||
            !curl_set(curl.handle, CURLOPT_TIMEOUT_MS, remaining) ||
            !curl_set(curl.handle, CURLOPT_CONNECTTIMEOUT_MS, connect)) {
            return {.error = "curl didn't take its settings"};
        }

        const CURLcode result = curl_easy_perform(curl.handle);
        long status = 0;
        // NOLINTNEXTLINE(cppcoreguidelines-pro-type-vararg): curl takes options by varargs
        if (curl_easy_getinfo(curl.handle, CURLINFO_RESPONSE_CODE, &status) != CURLE_OK) {
            return {.error = "curl didn't say how the answer went"};
        }
        if (result != CURLE_OK) {
            if (answer.too_large) {
                return {.error = "GitHub's answer is too large"};
            }
            if (cancelled != nullptr && cancelled->load(std::memory_order_acquire)) {
                return {.error = "the update check was cancelled"};
            }
            if (result == CURLE_OPERATION_TIMEDOUT) {
                return {.error = "the update check timed out"};
            }
            return {.error = curl_easy_strerror(result)};
        }
        if (status >= 300 && status < 400 && !answer.location.empty()) {
            if (redirects >= MOST_REDIRECTS) {
                return {.error = "GitHub redirected too many times"};
            }
            ++redirects;
            const std::optional<std::string> next = resolve_update_location(*parsed, answer.location);
            if (!next) {
                return {.error = "the redirect doesn't read"};
            }
            current_url = *next;
            continue;
        }
        if (status < 200 || status >= 300) {
            return {.error = std::format("GitHub answered {}", status)};
        }

        const std::optional<std::string> latest = latest_release_tag(answer.body);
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

void UpdateCheck::start(std::string url, std::string current) {
    cancel();
    immediate_.reset();
    if (url.empty()) {
        return;
    }
    cancelled_ = std::make_shared<std::atomic<bool>>(false);
    try {
        work_.emplace([address = std::move(url), now = std::move(current), flag = cancelled_] {
            return check_release(address, now, flag.get());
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

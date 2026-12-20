// SPDX-License-Identifier: GPL-3.0-or-later
#include <update/update_check.hh>

#include <update/release_json.hh>

#include <array>
#include <atomic>
#include <charconv>
#include <cstddef>
#include <curl/curl.h>
#include <exception>
#include <format>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <thread>  // NOLINT(portability-restrict-system-includes): the check's thread, which nothing joins
#include <utility>

namespace wh::app {

struct UpdateCheck::Shared {
    std::mutex mutex;
    std::optional<UpdateOutcome> outcome;
    std::atomic<bool> cancelled{false};
};

namespace {

// How much of GitHub's answer is kept: the release object is a few thousand
// bytes, and anything far larger isn't read.
constexpr std::size_t MOST_ANSWER_BYTES = std::size_t{256} * 1024;
constexpr long CONNECT_TIMEOUT_S = 4;
constexpr long TOTAL_TIMEOUT_S = 6;
constexpr long MOST_REDIRECTS = 3;
constexpr std::string_view HTTPS = "https";
constexpr std::string_view HTTP = "http";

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

struct Url {
    std::string scheme;
    std::string authority;
    std::string host;
    std::string path;
};

bool valid_port(std::string_view port) {
    if (port.empty()) {
        return false;
    }
    unsigned int value = 0;
    const auto [end, error] = std::from_chars(port.data(), port.data() + port.size(), value);
    return error == std::errc() && end == port.data() + port.size() && value > 0 && value <= 65535;
}

std::optional<Url> parse_url(std::string_view text) {
    const std::size_t scheme_end = text.find("://");
    if (scheme_end == std::string_view::npos) {
        return std::nullopt;
    }
    std::string scheme = lower_ascii(text.substr(0, scheme_end));
    if (scheme != HTTP && scheme != HTTPS) {
        return std::nullopt;
    }
    const std::string_view rest = text.substr(scheme_end + 3);
    for (const char c : rest) {
        if (static_cast<unsigned char>(c) <= 0x20 || c == '#' || c == '@') {
            return std::nullopt;
        }
    }
    const std::size_t slash = rest.find('/');
    const std::string_view authority = rest.substr(0, slash == std::string_view::npos ? rest.size() : slash);
    const std::string_view path = slash == std::string_view::npos ? std::string_view("/") : rest.substr(slash);
    if (authority.empty()) {
        return std::nullopt;
    }
    std::string host;
    if (authority.front() == '[') {
        const std::size_t close = authority.find(']');
        if (close == std::string_view::npos) {
            return std::nullopt;
        }
        host = lower_ascii(authority.substr(0, close + 1));
        const std::string_view after = authority.substr(close + 1);
        if (!after.empty() && (after.front() != ':' || !valid_port(after.substr(1)))) {
            return std::nullopt;
        }
    } else {
        const std::size_t colon = authority.rfind(':');
        std::string_view name = authority;
        if (colon != std::string_view::npos) {
            if (authority.find(':') != colon || !valid_port(authority.substr(colon + 1))) {
                return std::nullopt;
            }
            name = authority.substr(0, colon);
        }
        if (name.empty()) {
            return std::nullopt;
        }
        for (const char c : name) {
            const bool allowed =
                (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '.' || c == '-';
            if (!allowed) {
                return std::nullopt;
            }
        }
        host = lower_ascii(name);
    }
    return Url{.scheme = std::move(scheme),
               .authority = std::string(authority),
               .host = std::move(host),
               .path = std::string(path)};
}

bool loopback_host(const Url& url) { return url.host == "127.0.0.1" || url.host == "localhost" || url.host == "[::1]"; }

std::string resolve_location(const Url& base, std::string_view location) {
    if (location.starts_with("//")) {
        return base.scheme + ":" + std::string(location);
    }
    if (location.starts_with('/')) {
        return base.scheme + "://" + base.authority + std::string(location);
    }
    if (location.find("://") != std::string_view::npos) {
        return std::string(location);
    }
    std::string folder = base.path;
    const std::size_t slash = folder.rfind('/');
    folder.resize(slash == std::string::npos ? 0 : slash + 1);
    return base.scheme + "://" + base.authority + folder + std::string(location);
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
    const std::optional<Url> first = parse_url(url);
    if (!first) {
        return {.error = "the release address doesn't read"};
    }
    const bool loopback_test = first->scheme == HTTP && loopback_host(*first);
    if (!loopback_test && first->scheme != HTTPS) {
        return {.error = "the release address isn't HTTPS"};
    }

    static const bool CURL_STARTED = [] { return curl_global_init(CURL_GLOBAL_DEFAULT) == CURLE_OK; }();
    if (!CURL_STARTED) {
        return {.error = "curl doesn't start"};
    }

    CURL* curl = curl_easy_init();
    if (curl == nullptr) {
        return {.error = "curl doesn't start"};
    }

    Answer answer;
    const std::string agent = "WORMHEAD";
    curl_slist* headers = curl_slist_append(nullptr, "Accept: application/vnd.github+json");
    if (headers == nullptr) {
        curl_easy_cleanup(curl);
        return {.error = "curl doesn't start"};
    }

    bool configured =
        curl_set(curl, CURLOPT_USERAGENT, agent.c_str()) && curl_set(curl, CURLOPT_HTTPHEADER, headers) &&
        curl_set(curl, CURLOPT_FOLLOWLOCATION, 0L) && curl_set(curl, CURLOPT_CONNECTTIMEOUT, CONNECT_TIMEOUT_S) &&
        curl_set(curl, CURLOPT_TIMEOUT, TOTAL_TIMEOUT_S) && curl_set(curl, CURLOPT_NOSIGNAL, 1L) &&
        curl_set(curl, CURLOPT_FAILONERROR, 1L) &&
        curl_set(curl, CURLOPT_PROTOCOLS_STR, loopback_test ? "http" : "https") &&
        curl_set(curl, CURLOPT_WRITEFUNCTION, collect) && curl_set(curl, CURLOPT_WRITEDATA, &answer) &&
        curl_set(curl, CURLOPT_HEADERFUNCTION, collect_header) && curl_set(curl, CURLOPT_HEADERDATA, &answer);
    if (loopback_test) {
        configured = configured && curl_set(curl, CURLOPT_NOPROXY, "127.0.0.1,localhost");
    }
    if (cancelled != nullptr) {
        configured = configured && curl_set(curl, CURLOPT_NOPROGRESS, 0L) &&
                     curl_set(curl, CURLOPT_XFERINFOFUNCTION, abort_when_cancelled) &&
                     curl_set(curl, CURLOPT_XFERINFODATA, cancelled);
    }
    if (!configured) {
        curl_slist_free_all(headers);
        curl_easy_cleanup(curl);
        return {.error = "curl didn't take its settings"};
    }

    std::string current_url(url);
    long redirects = 0;
    while (true) {
        const std::optional<Url> parsed = parse_url(current_url);
        if (!parsed) {
            curl_slist_free_all(headers);
            curl_easy_cleanup(curl);
            return {.error = "the release address doesn't read"};
        }
        if (loopback_test) {
            if (parsed->scheme != HTTP || !loopback_host(*parsed)) {
                curl_slist_free_all(headers);
                curl_easy_cleanup(curl);
                return {.error = "the release address isn't a loopback HTTP address"};
            }
        } else if (parsed->scheme != HTTPS) {
            curl_slist_free_all(headers);
            curl_easy_cleanup(curl);
            return {.error = "the release address isn't HTTPS"};
        }

        answer = Answer{};
        if (!curl_set(curl, CURLOPT_URL, current_url.c_str())) {
            curl_slist_free_all(headers);
            curl_easy_cleanup(curl);
            return {.error = "curl didn't take its settings"};
        }
        const CURLcode result = curl_easy_perform(curl);
        long status = 0;
        // NOLINTNEXTLINE(cppcoreguidelines-pro-type-vararg): curl takes options by varargs
        curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &status);
        if (result != CURLE_OK) {
            curl_slist_free_all(headers);
            curl_easy_cleanup(curl);
            if (answer.too_large) {
                return {.error = "GitHub's answer is too large"};
            }
            if (cancelled != nullptr && cancelled->load(std::memory_order_acquire)) {
                return {.error = "the update check was cancelled"};
            }
            return {.error = curl_easy_strerror(result)};
        }
        if (status >= 300 && status < 400 && !answer.location.empty()) {
            if (redirects >= MOST_REDIRECTS) {
                curl_slist_free_all(headers);
                curl_easy_cleanup(curl);
                return {.error = "GitHub redirected too many times"};
            }
            ++redirects;
            current_url = resolve_location(*parsed, answer.location);
            continue;
        }
        curl_slist_free_all(headers);
        curl_easy_cleanup(curl);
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
    auto shared = std::make_shared<Shared>();
    shared_ = shared;
    try {
        std::thread worker([shared, address = std::move(url), now = std::move(current)] {
            UpdateOutcome outcome = check_release(address, now, &shared->cancelled);
            const std::lock_guard lock(shared->mutex);
            shared->outcome = std::move(outcome);
        });
        worker.detach();
    } catch (const std::exception& error) {
        shared_.reset();
        immediate_ = UpdateOutcome{.error = error.what()};
    } catch (...) {
        shared_.reset();
        immediate_ = UpdateOutcome{.error = "the update check didn't start"};
    }
}

void UpdateCheck::cancel() {
    if (shared_) {
        shared_->cancelled.store(true, std::memory_order_release);
        shared_.reset();
    }
}

std::optional<UpdateOutcome> UpdateCheck::follow() {
    if (shared_) {
        std::optional<UpdateOutcome> outcome;
        {
            const std::lock_guard lock(shared_->mutex);
            if (shared_->outcome) {
                outcome = std::move(*shared_->outcome);
            }
        }
        if (!outcome) {
            return std::nullopt;
        }
        shared_.reset();
        return outcome;
    }
    if (immediate_) {
        UpdateOutcome outcome = std::move(*immediate_);
        immediate_.reset();
        return outcome;
    }
    return std::nullopt;
}

}  // namespace wh::app

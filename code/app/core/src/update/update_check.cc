// SPDX-License-Identifier: GPL-3.0-or-later
#include <update/update_check.hh>

#include <update/release_json.hh>

#include <array>
#include <atomic>
#include <cstddef>
#include <curl/curl.h>
#include <exception>
#include <format>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>

namespace wh::app {

namespace {

// How much of GitHub's answer is kept: the release object is a few thousand
// bytes, and anything far larger isn't read.
constexpr std::size_t MOST_ANSWER_BYTES = 256 * 1024;
constexpr long CONNECT_TIMEOUT_S = 4;
constexpr long TOTAL_TIMEOUT_S = 6;
constexpr long MOST_REDIRECTS = 3;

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

bool loopback_http(std::string_view url) {
    return url.starts_with("http://127.0.0.1:") || url.starts_with("http://localhost:");
}

struct Answer {
    std::string body;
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

int abort_when_cancelled(void* data, curl_off_t, curl_off_t, curl_off_t, curl_off_t) {
    const auto* cancelled = static_cast<const std::atomic<bool>*>(data);
    return cancelled != nullptr && cancelled->load(std::memory_order_acquire) ? 1 : 0;
}

template <typename Value>
bool curl_set(CURL* curl, CURLoption option, Value value) {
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
    if (!tag.empty() && (tag.front() == 'v' || tag.front() == 'V')) {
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
    if (!tag) {
        return std::nullopt;
    }
    const std::optional<ReleaseVersion> version = release_version(*tag);
    if (!version) {
        return std::nullopt;
    }
    return std::format("{}.{}.{}", version->major, version->minor, version->patch);
}

UpdateOutcome check_release(std::string_view url, std::string_view current, const std::atomic<bool>* cancelled) {
    const char* protocols = nullptr;
    if (url.starts_with("https://")) {
        protocols = "https";
    } else if (loopback_http(url)) {
        protocols = "http";
    } else {
        return {.error = "the release address isn't HTTPS"};
    }

    static const bool started = [] { return curl_global_init(CURL_GLOBAL_DEFAULT) == CURLE_OK; }();
    if (!started) {
        return {.error = "curl doesn't start"};
    }

    CURL* curl = curl_easy_init();
    if (curl == nullptr) {
        return {.error = "curl doesn't start"};
    }

    Answer answer;
    const std::string address(url);
    const std::string agent = "WORMHEAD";
    curl_slist* headers = curl_slist_append(nullptr, "Accept: application/vnd.github+json");
    if (headers == nullptr) {
        curl_easy_cleanup(curl);
        return {.error = "curl doesn't start"};
    }

    bool configured = curl_set(curl, CURLOPT_URL, address.c_str()) &&
                      curl_set(curl, CURLOPT_USERAGENT, agent.c_str()) &&
                      curl_set(curl, CURLOPT_HTTPHEADER, headers) &&
                      curl_set(curl, CURLOPT_FOLLOWLOCATION, 1L) &&
                      curl_set(curl, CURLOPT_MAXREDIRS, MOST_REDIRECTS) &&
                      curl_set(curl, CURLOPT_CONNECTTIMEOUT, CONNECT_TIMEOUT_S) &&
                      curl_set(curl, CURLOPT_TIMEOUT, TOTAL_TIMEOUT_S) && curl_set(curl, CURLOPT_NOSIGNAL, 1L) &&
                      curl_set(curl, CURLOPT_FAILONERROR, 1L) &&
                      curl_set(curl, CURLOPT_PROTOCOLS_STR, protocols) &&
                      curl_set(curl, CURLOPT_NOPROXY, "127.0.0.1,localhost") &&
                      curl_set(curl, CURLOPT_WRITEFUNCTION, collect) &&
                      curl_set(curl, CURLOPT_WRITEDATA, &answer);
    if (cancelled != nullptr) {
        configured = configured && curl_set(curl, CURLOPT_NOPROGRESS, 0L) &&
                     curl_set(curl, CURLOPT_XFERINFOFUNCTION, abort_when_cancelled) &&
                     curl_set(curl, CURLOPT_XFERINFODATA, const_cast<std::atomic<bool>*>(cancelled));
    }
    if (!configured) {
        curl_slist_free_all(headers);
        curl_easy_cleanup(curl);
        return {.error = "curl didn't take its settings"};
    }

    const CURLcode result = curl_easy_perform(curl);
    long status = 0;
    curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &status);
    curl_slist_free_all(headers);
    curl_easy_cleanup(curl);

    if (result != CURLE_OK) {
        if (answer.too_large) {
            return {.error = "GitHub's answer is too large"};
        }
        if (cancelled != nullptr && cancelled->load(std::memory_order_acquire)) {
            return {.error = "the update check was cancelled"};
        }
        return {.error = curl_easy_strerror(result)};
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

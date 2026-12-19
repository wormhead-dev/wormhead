// SPDX-License-Identifier: GPL-3.0-or-later
#include <update/update_check.hh>

#include <array>
#include <charconv>
#include <cstddef>
#include <curl/curl.h>
#include <exception>
#include <format>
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

// The marker that comes before a JSON string value, `key` and its quotes.
std::optional<std::string> json_string(std::string_view json, std::string_view key) {
    const std::string needle = std::format("\"{}\"", key);
    std::size_t at = json.find(needle);
    if (at == std::string_view::npos) {
        return std::nullopt;
    }

    at += needle.size();
    const auto skip_space = [&json, &at] {
        while (at < json.size() && (json[at] == ' ' || json[at] == '\t' || json[at] == '\r' || json[at] == '\n')) {
            ++at;
        }
    };
    skip_space();
    if (at >= json.size() || json[at] != ':') {
        return std::nullopt;
    }
    ++at;
    skip_space();
    if (at >= json.size() || json[at] != '"') {
        return std::nullopt;
    }
    ++at;

    std::string value;
    while (at < json.size()) {
        const char c = json[at++];
        if (c == '"') {
            return value;
        }
        if (c != '\\') {
            value.push_back(c);
            continue;
        }
        if (at >= json.size()) {
            return std::nullopt;
        }
        const char escape = json[at++];
        switch (escape) {
        case '"':
        case '\\':
        case '/':
            value.push_back(escape);
            break;
        case 'b':
            value.push_back('\b');
            break;
        case 'f':
            value.push_back('\f');
            break;
        case 'n':
            value.push_back('\n');
            break;
        case 'r':
            value.push_back('\r');
            break;
        case 't':
            value.push_back('\t');
            break;
        case 'u': {
            if (at + 4 > json.size()) {
                return std::nullopt;
            }
            unsigned int code = 0;
            for (int i = 0; i < 4; ++i) {
                const char digit = json[at++];
                code <<= 4;
                if (digit >= '0' && digit <= '9') {
                    code |= static_cast<unsigned int>(digit - '0');
                } else if (digit >= 'a' && digit <= 'f') {
                    code |= static_cast<unsigned int>(digit - 'a' + 10);
                } else if (digit >= 'A' && digit <= 'F') {
                    code |= static_cast<unsigned int>(digit - 'A' + 10);
                } else {
                    return std::nullopt;
                }
            }
            // Tags and URLs are ASCII; another code point has no place here.
            if (code > 0x7F) {
                return std::nullopt;
            }
            value.push_back(static_cast<char>(code));
            break;
        }
        default:
            return std::nullopt;
        }
    }
    return std::nullopt;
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

}  // namespace

std::optional<ReleaseVersion> release_version(std::string_view tag) {
    if (!tag.empty() && (tag.front() == 'v' || tag.front() == 'V')) {
        tag.remove_prefix(1);
    }
    std::array<int, 3> parts{};
    std::size_t start = 0;
    for (std::size_t i = 0; i < parts.size(); ++i) {
        const std::size_t dot = tag.find('.', start);
        const bool last = i == parts.size() - 1;
        if (last != (dot == std::string_view::npos)) {
            return std::nullopt;
        }
        const std::string_view part = tag.substr(start, dot == std::string_view::npos ? dot : dot - start);
        if (part.empty() || part.size() > 9) {
            return std::nullopt;
        }
        for (const char digit : part) {
            if (digit < '0' || digit > '9') {
                return std::nullopt;
            }
        }
        const auto [end, error] = std::from_chars(part.data(), part.data() + part.size(), parts[i]);
        if (error != std::errc() || end != part.data() + part.size()) {
            return std::nullopt;
        }
        if (last) {
            break;
        }
        start = dot + 1;
    }
    return ReleaseVersion{.major = parts[0], .minor = parts[1], .patch = parts[2]};
}

bool newer_release(std::string_view current, std::string_view latest) {
    const std::optional<ReleaseVersion> now = release_version(current);
    const std::optional<ReleaseVersion> next = release_version(latest);
    return now && next && *next > *now;
}

std::optional<std::string> latest_release_tag(std::string_view json) {
    const std::optional<std::string> tag = json_string(json, "tag_name");
    if (!tag) {
        return std::nullopt;
    }
    const std::optional<ReleaseVersion> version = release_version(*tag);
    if (!version) {
        return std::nullopt;
    }
    return std::format("{}.{}.{}", version->major, version->minor, version->patch);
}

UpdateOutcome check_release(std::string_view url, std::string_view current) {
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

    curl_easy_setopt(curl, CURLOPT_URL, address.c_str());
    curl_easy_setopt(curl, CURLOPT_USERAGENT, agent.c_str());
    curl_easy_setopt(curl, CURLOPT_HTTPHEADER, headers);
    curl_easy_setopt(curl, CURLOPT_FOLLOWLOCATION, 1L);
    curl_easy_setopt(curl, CURLOPT_MAXREDIRS, MOST_REDIRECTS);
    curl_easy_setopt(curl, CURLOPT_CONNECTTIMEOUT, CONNECT_TIMEOUT_S);
    curl_easy_setopt(curl, CURLOPT_TIMEOUT, TOTAL_TIMEOUT_S);
    curl_easy_setopt(curl, CURLOPT_NOSIGNAL, 1L);
    curl_easy_setopt(curl, CURLOPT_FAILONERROR, 1L);
    curl_easy_setopt(curl, CURLOPT_PROTOCOLS_STR, "http,https");
    curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, collect);
    curl_easy_setopt(curl, CURLOPT_WRITEDATA, &answer);

    const CURLcode result = curl_easy_perform(curl);
    long status = 0;
    curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &status);
    curl_slist_free_all(headers);
    curl_easy_cleanup(curl);

    if (result != CURLE_OK) {
        if (answer.too_large) {
            return {.error = "GitHub's answer is too large"};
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

void UpdateCheck::start(std::string url, std::string current) {
    work_.reset();
    if (url.empty()) {
        return;
    }
    work_.emplace([address = std::move(url), now = std::move(current)] {
        return check_release(address, now);
    });
}

std::optional<UpdateOutcome> UpdateCheck::follow() {
    if (!work_ || !work_->done()) {
        return std::nullopt;
    }
    UpdateOutcome outcome;
    try {
        outcome = work_->take();
    } catch (const std::exception& error) {
        outcome = {.error = error.what()};
    } catch (...) {
        outcome = {.error = "the release check failed"};
    }
    work_.reset();
    return outcome;
}

}  // namespace wh::app

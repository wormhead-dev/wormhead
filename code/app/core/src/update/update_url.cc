// SPDX-License-Identifier: GPL-3.0-or-later
#include <update/update_url.hh>

#include <charconv>
#include <curl/curl.h>
#include <curl/urlapi.h>
#include <string>
#include <string_view>
#include <system_error>

namespace wh::app {

namespace {

std::string lower_ascii(std::string_view text) {
    std::string result;
    result.reserve(text.size());
    for (const char c : text) {
        result.push_back(c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c);
    }
    return result;
}

struct CurlUrl {
    CurlUrl() : handle(curl_url()) {}

    CurlUrl(const CurlUrl&) = delete;
    CurlUrl(CurlUrl&&) = delete;
    CurlUrl& operator=(const CurlUrl&) = delete;
    CurlUrl& operator=(CurlUrl&&) = delete;

    ~CurlUrl() {
        if (handle != nullptr) {
            curl_url_cleanup(handle);
        }
    }

    CURLU* handle;
};

std::optional<std::string> part(CURLU* handle, CURLUPart which, unsigned int flags) {
    char* raw = nullptr;
    if (curl_url_get(handle, which, &raw, flags) != CURLUE_OK || raw == nullptr) {
        return std::nullopt;
    }
    std::string value(raw);
    curl_free(raw);
    return value;
}

}  // namespace

std::optional<UpdateUrl> parse_update_url(std::string_view text) {
    CurlUrl url;
    if (url.handle == nullptr) {
        return std::nullopt;
    }
    const std::string input(text);
    if (curl_url_set(url.handle, CURLUPART_URL, input.c_str(), CURLU_DISALLOW_USER) != CURLUE_OK) {
        return std::nullopt;
    }
    if (part(url.handle, CURLUPART_FRAGMENT, CURLU_GET_EMPTY)) {
        return std::nullopt;
    }
    const std::optional<std::string> scheme_raw = part(url.handle, CURLUPART_SCHEME, 0);
    const std::optional<std::string> host_raw = part(url.handle, CURLUPART_HOST, 0);
    const std::optional<std::string> port_raw = part(url.handle, CURLUPART_PORT, CURLU_DEFAULT_PORT);
    if (!scheme_raw || !host_raw || !port_raw) {
        return std::nullopt;
    }
    const std::string scheme = lower_ascii(*scheme_raw);
    if (scheme != "http" && scheme != "https") {
        return std::nullopt;
    }
    const std::string host = lower_ascii(*host_raw);
    if (host.empty() || host.find(':') != std::string::npos) {
        return std::nullopt;
    }
    unsigned int number = 0;
    const auto [end, error] = std::from_chars(port_raw->data(), port_raw->data() + port_raw->size(), number);
    if (error != std::errc() || end != port_raw->data() + port_raw->size() || number == 0 || number > 65535) {
        return std::nullopt;
    }
    std::string path = part(url.handle, CURLUPART_PATH, 0).value_or("/");
    if (path.empty() || path.front() != '/') {
        path.insert(path.begin(), '/');
    }
    if (const std::optional<std::string> query = part(url.handle, CURLUPART_QUERY, CURLU_GET_EMPTY); query) {
        path += "?" + *query;
    }
    const std::optional<std::string> normalized = part(url.handle, CURLUPART_URL, 0);
    if (!normalized) {
        return std::nullopt;
    }
    return UpdateUrl{.scheme = scheme,
                     .host = host,
                     .port = static_cast<std::uint16_t>(number),
                     .path = std::move(path),
                     .url = *normalized};
}

bool loopback_http_url(const UpdateUrl& url) {
    return url.scheme == "http" && (url.host == "127.0.0.1" || url.host == "localhost");
}

std::optional<std::string> resolve_update_location(const UpdateUrl& base, std::string_view location) {
    CurlUrl url;
    if (url.handle == nullptr || location.empty()) {
        return std::nullopt;
    }
    const std::string base_text(base.url);
    const std::string relative(location);
    if (curl_url_set(url.handle, CURLUPART_URL, base_text.c_str(), CURLU_DISALLOW_USER) != CURLUE_OK) {
        return std::nullopt;
    }
    if (curl_url_set(url.handle, CURLUPART_URL, relative.c_str(), CURLU_DISALLOW_USER) != CURLUE_OK) {
        return std::nullopt;
    }
    const std::optional<UpdateUrl> target = parse_update_url(part(url.handle, CURLUPART_URL, 0).value_or(""));
    if (!target) {
        return std::nullopt;
    }
    return target->url;
}

}  // namespace wh::app

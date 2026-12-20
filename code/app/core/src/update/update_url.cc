// SPDX-License-Identifier: GPL-3.0-or-later
#include <update/update_url.hh>

#include <charconv>
#include <cstddef>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>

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

bool valid_port(std::string_view port) {
    if (port.empty()) {
        return false;
    }
    unsigned int value = 0;
    const auto [end, error] = std::from_chars(port.data(), port.data() + port.size(), value);
    return error == std::errc() && end == port.data() + port.size() && value > 0 && value <= 65535;
}

bool has_bad_byte(std::string_view text) {
    for (const char c : text) {
        if (static_cast<unsigned char>(c) <= 0x20 || c == '#') {
            return true;
        }
    }
    return false;
}

bool valid_host(std::string_view host) {
    if (host.empty()) {
        return false;
    }
    for (const char c : host) {
        const bool allowed =
            (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '.' || c == '-';
        if (!allowed) {
            return false;
        }
    }
    return true;
}

}  // namespace

std::optional<UpdateUrl> parse_update_url(std::string_view text) {
    if (has_bad_byte(text)) {
        return std::nullopt;
    }
    const std::size_t scheme_end = text.find("://");
    if (scheme_end == std::string_view::npos) {
        return std::nullopt;
    }
    std::string scheme = lower_ascii(text.substr(0, scheme_end));
    if (scheme != "http" && scheme != "https") {
        return std::nullopt;
    }
    const std::string_view rest = text.substr(scheme_end + 3);
    const std::size_t authority_end = rest.find_first_of("/?");
    const std::string_view authority =
        rest.substr(0, authority_end == std::string_view::npos ? rest.size() : authority_end);
    std::string path;
    if (authority_end == std::string_view::npos) {
        path = "/";
    } else if (rest[authority_end] == '?') {
        path = "/" + std::string(rest.substr(authority_end));
    } else {
        path = std::string(rest.substr(authority_end));
    }
    if (authority.empty() || authority.find('@') != std::string_view::npos) {
        return std::nullopt;
    }

    std::string_view name = authority;
    std::uint16_t port = scheme == "https" ? 443 : 80;
    const std::size_t colon = authority.rfind(':');
    if (colon != std::string_view::npos) {
        if (authority.find(':') != colon || !valid_port(authority.substr(colon + 1))) {
            return std::nullopt;
        }
        unsigned int number = 0;
        const auto [end, error] =
            std::from_chars(authority.data() + colon + 1, authority.data() + authority.size(), number);
        if (error != std::errc() || end != authority.data() + authority.size()) {
            return std::nullopt;
        }
        port = static_cast<std::uint16_t>(number);
        name = authority.substr(0, colon);
    }
    if (!valid_host(name)) {
        return std::nullopt;
    }
    return UpdateUrl{.scheme = std::move(scheme),
                     .authority = std::string(authority),
                     .host = lower_ascii(name),
                     .port = port,
                     .path = std::move(path)};
}

bool loopback_http_url(const UpdateUrl& url) {
    return url.scheme == "http" && (url.host == "127.0.0.1" || url.host == "localhost");
}

std::optional<std::string> resolve_update_location(const UpdateUrl& base, std::string_view location) {
    if (location.empty() || has_bad_byte(location)) {
        return std::nullopt;
    }
    std::string resolved;
    if (location.starts_with("//")) {
        resolved = base.scheme + ":" + std::string(location);
    } else if (location.starts_with('/')) {
        resolved = base.scheme + "://" + base.authority + std::string(location);
    } else if (location.find("://") != std::string_view::npos) {
        resolved = std::string(location);
    } else if (location.starts_with('?')) {
        resolved =
            base.scheme + "://" + base.authority + base.path.substr(0, base.path.find('?')) + std::string(location);
    } else {
        std::string folder = base.path.substr(0, base.path.find('?'));
        const std::size_t slash = folder.rfind('/');
        folder.resize(slash == std::string::npos ? 0 : slash + 1);
        resolved = base.scheme + "://" + base.authority + folder + std::string(location);
    }
    if (!parse_update_url(resolved)) {
        return std::nullopt;
    }
    return resolved;
}

}  // namespace wh::app

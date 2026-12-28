// SPDX-License-Identifier: GPL-3.0-or-later
#include <release_version.hh>

#include <array>
#include <cstddef>
#include <optional>
#include <string>
#include <string_view>

namespace wh::update {

namespace {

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

}  // namespace wh::update

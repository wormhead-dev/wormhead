// SPDX-License-Identifier: GPL-3.0-or-later
// A release's version as its tag writes it, and which of two is the newer.
#pragma once

#include <optional>
#include <string>
#include <string_view>

namespace wh::update {

// A release version as tags write it: MAJOR.MINOR.PATCH, with an optional
// leading v. The components follow cmake/ReadVersion.cmake: "0" or a number
// without a leading zero, of any length.
struct ReleaseVersion {
    std::string major{};
    std::string minor{};
    std::string patch{};

    bool operator==(const ReleaseVersion&) const = default;
    [[nodiscard]] bool operator<(const ReleaseVersion& other) const;
};

// `tag` as a release version: "0.2.1", "v0.2.1"; none for anything else,
// such as a build outside a release, a pre-release or a leading zero.
[[nodiscard]] std::optional<ReleaseVersion> release_version(std::string_view tag);

// Whether `latest` names a release newer than `current`; false when either
// doesn't parse.
[[nodiscard]] bool newer_release(std::string_view current, std::string_view latest);

}  // namespace wh::update

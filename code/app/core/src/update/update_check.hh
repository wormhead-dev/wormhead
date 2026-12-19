// SPDX-License-Identifier: GPL-3.0-or-later
// Whether GitHub has a release newer than this build, read once as the app
// starts. The read runs on a thread of its own and never holds a frame.
#pragma once

#include <wh/utils/background.hh>

#include <optional>
#include <string>
#include <string_view>

namespace wh::app {

// A release version as tags write it: MAJOR.MINOR.PATCH, with an optional
// leading v.
struct ReleaseVersion {
    int major = 0;
    int minor = 0;
    int patch = 0;

    bool operator==(const ReleaseVersion&) const = default;
    auto operator<=>(const ReleaseVersion&) const = default;
};

// `tag` as a release version: "0.2.1", "v0.2.1"; none for anything else,
// such as a build outside a release or a pre-release.
[[nodiscard]] std::optional<ReleaseVersion> release_version(std::string_view tag);

// Whether `latest` names a release newer than `current`; false when either
// doesn't parse.
[[nodiscard]] bool newer_release(std::string_view current, std::string_view latest);

// The `tag_name` of GitHub's latest-release answer `json` as a release
// version, without its leading v; none when the answer has none, or when
// its tag isn't a release version.
[[nodiscard]] std::optional<std::string> latest_release_tag(std::string_view json);

// What the check found: a release newer than this build, no newer release,
// or why it couldn't say.
struct UpdateOutcome {
    bool available = false;
    std::string latest;
    std::string error;

    bool operator==(const UpdateOutcome&) const = default;
};

// One GitHub latest-release answer, read over HTTP(S) with curl, for a build
// on `current`: `latest` names the newer release, when there is one. The
// answer is capped, redirects are followed, and the whole exchange has a
// short time limit. An expected failure reads "why".
[[nodiscard]] UpdateOutcome check_release(std::string_view url, std::string_view current);

// The check on its thread, started once and followed each frame.
class UpdateCheck {
public:
    UpdateCheck() = default;
    UpdateCheck(UpdateCheck&&) noexcept = default;
    UpdateCheck& operator=(UpdateCheck&&) = delete;
    ~UpdateCheck() = default;

    // Starts the read of `url` for a build on `current`; a URL that is empty
    // starts nothing.
    void start(std::string url, std::string current);

    // Its outcome once the read is done, taken once; none while it isn't.
    [[nodiscard]] std::optional<UpdateOutcome> follow();

private:
    std::optional<utils::Background<UpdateOutcome>> work_;
};

}  // namespace wh::app

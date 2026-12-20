// SPDX-License-Identifier: GPL-3.0-or-later
// Whether GitHub has a release newer than this build, read once as the app
// starts. The read runs on a thread of its own and never holds a frame.
#pragma once

#include <wh/utils/background.hh>

#include <atomic>
#include <memory>
#include <optional>
#include <string>
#include <string_view>

namespace wh::app {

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

// The `tag_name` of GitHub's latest-release answer `json` as a release
// version, without its leading v; none when the answer has none, or when
// its tag isn't a release version ("v1.2.3").
[[nodiscard]] std::optional<std::string> latest_release_tag(std::string_view json);

// What the check found: a release newer than this build, no newer release,
// or why it couldn't say.
struct UpdateOutcome {
    bool available = false;
    std::string latest{};
    std::string error{};

    bool operator==(const UpdateOutcome&) const = default;
};

// One GitHub latest-release answer, read over HTTPS with curl, for a build
// on `current`: `latest` names the newer release, when there is one. Only
// loopback HTTP addresses are read in plain HTTP, for the tests. Host names
// are resolved through wh-app-network's lookup, and curl connects to the
// resolved addresses. The answer is capped, redirects are followed only
// within the same rule, and the whole exchange has a short time limit. An
// expected failure reads "why".
[[nodiscard]] UpdateOutcome check_release(std::string_view url, std::string_view current,
                                          const std::shared_ptr<std::atomic<bool>>& cancelled = {});

// The check on its thread, started once and followed each frame. The thread
// joins before the app ends, and never waits on a native name lookup itself.
class UpdateCheck {
public:
    UpdateCheck() = default;
    UpdateCheck(UpdateCheck&&) noexcept = default;
    UpdateCheck& operator=(UpdateCheck&&) = delete;
    ~UpdateCheck();

    // Starts the read of `url` for a build on `current`; a URL that is empty
    // starts nothing.
    void start(std::string_view url, std::string_view current);

    // Stops a read still running, waiting for its worker to stop; the worker
    // doesn't hold a native lookup.
    void cancel();

    // Its outcome once the read is done, taken once; none while it isn't.
    [[nodiscard]] std::optional<UpdateOutcome> follow();

private:
    std::optional<utils::Background<UpdateOutcome>> work_;
    std::shared_ptr<std::atomic<bool>> cancelled_;
    std::optional<UpdateOutcome> immediate_;
};

}  // namespace wh::app

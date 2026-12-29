// SPDX-License-Identifier: GPL-3.0-or-later
// Whether GitHub has a release newer than this build, asked once as the app
// starts. The check runs on a thread of its own and never holds a frame.
#pragma once

#include <wh/utils/background.hh>

#include <atomic>
#include <expected>
#include <memory>
#include <optional>
#include <string>
#include <string_view>

namespace wh::update {

// What a finished check says: the newer release's version ("0.3.0"), nothing
// when no release is newer than this build, or why the check couldn't tell.
using ReleaseAnswer = std::expected<std::optional<std::string>, std::string>;

// The check on its thread, started once and followed each frame. Destroying
// it stops a check that still runs and waits for its thread: a few
// milliseconds while the check waits for a lookup or the network, so a quit
// doesn't wait for GitHub. On Windows one wait can't be cut short, the
// system's own check of the server's certificate, which can take seconds.
class UpdateCheck {
public:
    UpdateCheck() = default;
    UpdateCheck(UpdateCheck&&) noexcept = default;
    UpdateCheck& operator=(UpdateCheck&&) = delete;
    ~UpdateCheck();

    // Starts the check of `url`, GitHub's latest-release address, for a
    // build on `current`. An empty URL starts nothing. A check that still
    // runs is stopped first.
    void start(std::string_view url, std::string_view current);

    // The answer once the check is done, given once; none while it runs and
    // none when nothing was started.
    [[nodiscard]] std::optional<ReleaseAnswer> follow();

private:
    void stop();

    std::optional<utils::Background<ReleaseAnswer>> work_;
    std::shared_ptr<std::atomic<bool>> cancelled_;
    // The answer of a check whose thread didn't start.
    std::optional<ReleaseAnswer> not_started_;
};

}  // namespace wh::update

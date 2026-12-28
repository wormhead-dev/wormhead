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

namespace wh::update {

// What the check found: a release newer than this build, no newer release,
// or why it couldn't say.
struct UpdateOutcome {
    bool available = false;
    std::string latest{};
    std::string error{};

    bool operator==(const UpdateOutcome&) const = default;
};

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

}  // namespace wh::update

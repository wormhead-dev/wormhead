// SPDX-License-Identifier: GPL-3.0-or-later
// wh::renderer::match_view's engine sprites over the frame (right after the
// queue's drain): the network-break sign (sprite 595, netbreak.spr) sliding in
// from the right while a peer lags, and the telephone (sprite 70, phone.spr)
// that rings in a top corner for a while after a chat line comes in. Both are
// the engine's: the phone's countdown (set as a chat line is taken), its slide
// (eased each frame) and its side; the sign's slide is
#pragma once

#include <wh/renderer/resolve/driver_call.hh>
#include <wh/sim/match.hh>

#include <array>
#include <cstdint>
#include <optional>
#include <span>

namespace wh::renderer::match_view {

// A slide: `value` moved toward `target` by the larger of `least` and `decay`
// (16.16) of the distance, landing on it within a step. True when it was there
// already.
bool slew_toward(std::int32_t target, std::int32_t& value, std::int32_t least, std::int32_t decay);

// What the engine's clock hands the slides for a frame: its length in frames
// (16.16, which the frames shown sum), and the slides' least step and share of
// the distance; and message CAMERA_POINTER's weight for the camera, e to the -11.157
// seconds (16.16).
struct EngineSlew {
    std::int32_t slice = 0;
    std::int32_t least = 0;
    std::int32_t decay = 0;
    std::int32_t camera_ease = 0;
};

class Phone {
public:
    // How long a chat line rings it: 150 frames (0x960000).
    static constexpr std::int32_t RING_TIME = 0x960000;

    // A chat line from `sender` to `target` rings it when this machine's player
    // (`local_player`, the settings' local_player) listens to that player and
    // the line is for everyone (a negative target), for a group (16 to 21), or
    // from or to this machine's player. The listening flags start set and only
    // the chat's /mute commands clear them.
    void hear_chat(std::int32_t sender, std::int32_t target, std::int32_t local_player);
    // A step's commands as the engine takes them: each chat line's sender
    // and target (sim::ChatLine).
    void hear(std::span<const sim::Command> commands, std::int32_t local_player);

    // The chat line shut, or the history's shutting key: the countdown is
    // cleared.
    void hush() { ringing_ = 0; }

    // The frame's part: the countdown runs down by the frame's length, and the
    // slide eases in while it runs, out once it has run down. `kept_back` is
    // the chat typed into or the second HUD bar formula, which keep it out.
    void timing(const EngineSlew& slew, bool kept_back);

    // The frame's two draws: the sign at its slide (0 off screen to the right)
    // and, unless the frontend disables it or it has not slid in, the phone, on
    // the side the last frame's cursors leaned (read while it is out). Both
    // turn with the frames shown (`time_shown`), a frame every 50.
    [[nodiscard]] std::array<std::optional<renderer::driver::DrawSprite>, 2> sprites(std::int32_t screen_width,
                                                                                     std::int32_t screen_height,
                                                                                     std::int32_t time_shown,
                                                                                     std::int32_t lean, bool disabled,
                                                                                     std::int32_t sign_slide);

    [[nodiscard]] std::int32_t ringing() const { return ringing_; }

    [[nodiscard]] std::int32_t slide() const { return slide_; }

    [[nodiscard]] std::int32_t side() const { return side_; }

private:
    std::int32_t ringing_ = 0;
    std::int32_t slide_ = 0;
    std::int32_t side_ = 0;
};

}  // namespace wh::renderer::match_view

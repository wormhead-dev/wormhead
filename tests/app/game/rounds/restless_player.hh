// SPDX-License-Identifier: GPL-3.0-or-later
// A made-up player for whole matches: keys and clicks as they come, the same
// ones for the same seed.
#pragma once

#include <wh/controls/devices/devices.hh>
#include <wh/controls/events/key.hh>
#include <wh/controls/events/key_event.hh>
#include <wh/controls/events/mouse_button.hh>
#include <wh/controls/events/pointer_button_event.hh>
#include <wh/controls/events/pointer_motion.hh>

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <random>

namespace wh::game::testing {

// A player who picks weapons, aims, walks, jumps, points and fires as it comes.
class RestlessPlayer {
public:
    explicit RestlessPlayer(std::uint32_t seed) : chance_(seed) {}

    // What they do at `ms` of their machine's time.
    void play(std::uint64_t ms, controls::Devices& devices) {
        if (ms < next_ms_) {
            return;
        }

        if (held_) {
            devices.apply(controls::KeyEvent{.key = *held_, .down = false});
            held_.reset();
            next_ms_ = ms + pick(20, 200);
            return;
        }

        using controls::Key;
        constexpr std::array KEYS{Key::F1,    Key::F2,    Key::F3,     Key::F4,        Key::F5,
                                  Key::F6,    Key::F7,    Key::F8,     Key::LEFT,      Key::RIGHT,
                                  Key::UP,    Key::DOWN,  Key::SPACE,  Key::SPACE,     Key::LEFT,
                                  Key::RIGHT, Key::SPACE, Key::RETURN, Key::BACKSPACE, Key::SPACE};
        constexpr std::uint32_t CLICKS = 2;
        const std::uint32_t what = pick(0, KEYS.size() + CLICKS);
        if (what < KEYS.size()) {
            held_ = KEYS.at(what);
            devices.apply(controls::KeyEvent{.key = *held_, .down = true});
        } else {
            constexpr std::int32_t FAR = 200;
            constexpr std::size_t SPAN = std::size_t{2} * std::size_t{FAR};
            devices.apply(controls::PointerMotion{.dx = static_cast<std::int32_t>(pick(0, SPAN)) - FAR,
                                                  .dy = static_cast<std::int32_t>(pick(0, SPAN)) - FAR});
            devices.apply(controls::PointerButtonEvent{.button = controls::MouseButton::LEFT, .down = !pressed_});
            pressed_ = !pressed_;
        }

        next_ms_ = ms + pick(40, 400);
    }

private:
    std::uint32_t pick(std::uint32_t from, std::size_t until) {
        return from + static_cast<std::uint32_t>(chance_() % (until - from));
    }

    std::minstd_rand chance_;
    std::uint64_t next_ms_ = 0;
    std::optional<controls::Key> held_;
    bool pressed_ = false;
};

}  // namespace wh::game::testing

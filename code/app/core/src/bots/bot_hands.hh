// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <wh/controls/devices/devices.hh>
#include <wh/controls/events/key.hh>
#include <wh/controls/events/pointer_motion.hh>
#include <wh/math/random.hh>

#include <cstdint>
#include <deque>

namespace wh::app {

// A bot's hands on the keys and the mouse of its own machine, which the
// match reads as it reads a player's. They do what comes to mind: walk,
// jump, pick a weapon, aim, fire, and walk off. What a turn is made of is
// drawn from a seed, so the same seed plays the same turns.
class BotHands {
public:
    explicit BotHands(std::uint32_t seed) : chance_(seed) {}

    // What they do at `now_ms`, once a frame before the match's own; `turn`
    // while the bot's turn is under way. Out of it they let go of
    // everything, and the next turn starts on something new.
    void play(std::uint64_t now_ms, bool turn, controls::Devices& devices);

private:
    // One thing they do: a key held, or without one the mouse moved and
    // clicked, and the wait after it.
    struct Move {
        controls::Key key = controls::Key::NONE;
        controls::PointerMotion motion;
        std::uint32_t held_ms = 0;
        std::uint32_t wait_ms = 0;
    };

    // A shot, from the walk before it to the walk after it.
    void think_of_a_shot();
    void walk();
    void press(controls::Key key, std::uint32_t held_ms);
    void begin(const Move& move, controls::Devices& devices);
    void let_go(controls::Devices& devices);
    // A number from `least` to `most`, and true `percent` times in a hundred.
    [[nodiscard]] std::uint32_t pick(std::uint32_t least, std::uint32_t most);
    [[nodiscard]] bool likely(std::uint32_t percent);

    math::Lcg chance_;
    // What is still to do, the first under way while `holding_`.
    std::deque<Move> moves_;
    bool holding_ = false;
    bool in_turn_ = false;
    std::uint64_t next_ms_ = 0;
};

}  // namespace wh::app

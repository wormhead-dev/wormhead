// SPDX-License-Identifier: GPL-3.0-or-later
#include <bots/bot_hands.hh>

#include <wh/controls/devices/devices.hh>
#include <wh/controls/events/key.hh>
#include <wh/controls/events/key_event.hh>
#include <wh/controls/events/mouse_button.hh>
#include <wh/controls/events/pointer_button_event.hh>
#include <wh/controls/events/pointer_motion.hh>

#include <array>
#include <cstdint>

namespace wh::app {

namespace {

using controls::Key;

// A key pressed, not held, and the wait between two things done.
constexpr std::uint32_t TAP_MS = 60;
constexpr std::uint32_t SHORTEST_WAIT_MS = 80;
constexpr std::uint32_t LONGEST_WAIT_MS = 260;
// How far the mouse goes for a weapon that wants a place.
constexpr std::uint32_t REACH = 250;
// A generator's low bits repeat soonest, so a draw takes the high ones.
constexpr std::uint32_t LOW_BITS = 16;

// The weapons' keys, a row of the weapon panel each. The first rows hold what
// flies and what is thrown, so they come up more often.
constexpr std::array WEAPON_KEYS{Key::F1, Key::F1, Key::F2, Key::F2, Key::F3, Key::F4,
                                 Key::F5, Key::F6, Key::F7, Key::F8, Key::F9};
constexpr std::array FUSE_KEYS{Key::DIGIT_1, Key::DIGIT_2, Key::DIGIT_3, Key::DIGIT_4, Key::DIGIT_5};
constexpr auto LAST_WEAPON_KEY = static_cast<std::uint32_t>(WEAPON_KEYS.size() - 1);
constexpr auto LAST_FUSE_KEY = static_cast<std::uint32_t>(FUSE_KEYS.size() - 1);
constexpr std::uint32_t EVENLY = 50;

}  // namespace

void BotHands::play(std::uint64_t now_ms, bool turn, controls::Devices& devices) {
    if (!turn) {
        let_go(devices);
        moves_.clear();
        in_turn_ = false;
        return;
    }

    if (!in_turn_) {
        in_turn_ = true;
        next_ms_ = now_ms + pick(SHORTEST_WAIT_MS, LONGEST_WAIT_MS);
    }

    if (now_ms < next_ms_) {
        return;
    }

    if (holding_) {
        next_ms_ = now_ms + moves_.front().wait_ms;
        let_go(devices);
        moves_.pop_front();
        return;
    }

    if (moves_.empty()) {
        think_of_a_shot();
    }

    begin(moves_.front(), devices);
    next_ms_ = now_ms + moves_.front().held_ms;
}

void BotHands::think_of_a_shot() {
    constexpr std::uint32_t WALKS_FIRST = 60;
    constexpr std::uint32_t OTHER_WEAPON = 80;
    constexpr std::uint32_t MOST_WEAPON_TAPS = 3;
    constexpr std::uint32_t LEAST_AIM_MS = 60;
    constexpr std::uint32_t MOST_AIM_MS = 700;
    constexpr std::uint32_t SETS_FUSE = 35;
    constexpr std::uint32_t LEAST_POWER_MS = 250;
    constexpr std::uint32_t MOST_POWER_MS = 1200;

    if (likely(WALKS_FIRST)) {
        walk();
    }

    if (likely(OTHER_WEAPON)) {
        const Key row = WEAPON_KEYS.at(pick(0, LAST_WEAPON_KEY));
        for (std::uint32_t taps = pick(1, MOST_WEAPON_TAPS); taps > 0; --taps) {
            press(row, TAP_MS);
        }
    }

    const Key aim = likely(EVENLY) ? Key::UP : Key::DOWN;
    press(aim, pick(LEAST_AIM_MS, MOST_AIM_MS));
    if (likely(SETS_FUSE)) {
        press(FUSE_KEYS.at(pick(0, LAST_FUSE_KEY)), TAP_MS);
    }

    // A weapon that wants a place gets one; the others don't mind.
    const auto reach = [this] {
        return static_cast<std::int32_t>(pick(0, 2 * REACH)) - static_cast<std::int32_t>(REACH);
    };
    moves_.push_back({.key = Key::NONE,
                      .motion = {.dx = reach(), .dy = reach()},
                      .held_ms = TAP_MS,
                      .wait_ms = pick(SHORTEST_WAIT_MS, LONGEST_WAIT_MS)});
    press(Key::SPACE, pick(LEAST_POWER_MS, MOST_POWER_MS));
    // Away from what was just fired.
    walk();
}

void BotHands::walk() {
    constexpr std::uint32_t LEAST_WALK_MS = 150;
    constexpr std::uint32_t MOST_WALK_MS = 1300;
    constexpr std::uint32_t JUMPS = 40;
    constexpr std::uint32_t FLIPS_BACK = 30;

    const Key way = likely(EVENLY) ? Key::LEFT : Key::RIGHT;
    press(way, pick(LEAST_WALK_MS, MOST_WALK_MS));
    if (likely(JUMPS)) {
        press(likely(FLIPS_BACK) ? Key::BACKSPACE : Key::RETURN, TAP_MS);
    }
}

void BotHands::press(Key key, std::uint32_t held_ms) {
    moves_.push_back(
        {.key = key, .motion = {}, .held_ms = held_ms, .wait_ms = pick(SHORTEST_WAIT_MS, LONGEST_WAIT_MS)});
}

void BotHands::begin(const Move& move, controls::Devices& devices) {
    holding_ = true;
    if (move.key != Key::NONE) {
        devices.apply(controls::KeyEvent{.key = move.key, .down = true});
        return;
    }

    devices.apply(move.motion);
    devices.apply(controls::PointerButtonEvent{.button = controls::MouseButton::LEFT, .down = true});
}

void BotHands::let_go(controls::Devices& devices) {
    if (!holding_) {
        return;
    }

    holding_ = false;
    const Move& move = moves_.front();
    if (move.key != Key::NONE) {
        devices.apply(controls::KeyEvent{.key = move.key, .down = false});
        return;
    }

    devices.apply(controls::PointerButtonEvent{.button = controls::MouseButton::LEFT, .down = false});
}

std::uint32_t BotHands::pick(std::uint32_t least, std::uint32_t most) {
    return least + ((chance_.next() >> LOW_BITS) % (most - least + 1));
}

bool BotHands::likely(std::uint32_t percent) {
    constexpr std::uint32_t HUNDRED = 100;
    return pick(1, HUNDRED) <= percent;
}

}  // namespace wh::app

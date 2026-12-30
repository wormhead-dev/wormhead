// SPDX-License-Identifier: GPL-3.0-or-later
#include <bots/bot_hands.hh>

#include <wh/controls/devices/devices.hh>
#include <wh/controls/events/key.hh>
#include <wh/controls/events/mouse_button.hh>

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace {

using wh::app::BotHands;
using wh::controls::Control;
using wh::controls::Devices;
using wh::controls::Key;

constexpr std::uint64_t FRAME_MS = 20;
constexpr std::uint64_t TURN_MS = 120'000;
constexpr std::uint32_t SEED = 7;
constexpr std::array CONTROLS{Control(Key::LEFT), Control(Key::RIGHT), Control(Key::UP),
                              Control(Key::DOWN), Control(Key::SPACE), Control(Key::RETURN),
                              Control(Key::F1),   Control(Key::F2),    Control(Key::F3),
                              Control(Key::F4),   Control(Key::F5),    Control(wh::controls::MouseButton::LEFT)};

using Held = std::array<bool, CONTROLS.size()>;

Held held(const Devices& devices) {
    Held now{};
    std::ranges::transform(CONTROLS, now.begin(), [&](Control control) { return devices.down(control); });
    return now;
}

// What the hands hold, frame by frame, through a turn.
std::vector<Held> turn_of(BotHands& hands, Devices& devices, std::uint64_t from_ms) {
    std::vector<Held> frames;
    for (std::uint64_t ms = from_ms; ms < from_ms + TURN_MS; ms += FRAME_MS) {
        hands.play(ms, true, devices);
        frames.push_back(held(devices));
    }

    return frames;
}

}  // namespace

TEST_CASE("a bot's hands walk, aim, pick weapons, point and fire, one thing at a time", "[app]") {
    BotHands hands(SEED);
    Devices devices;
    const std::vector<Held> frames = turn_of(hands, devices, 0);
    for (const Control control : CONTROLS) {
        CAPTURE(control.index());
        CHECK(devices.presses(control) > 0);
    }

    CHECK(std::ranges::all_of(frames, [](const Held& now) { return std::ranges::count(now, true) <= 1; }));
}

TEST_CASE("a bot's hands let go of everything as its turn ends, and hold nothing out of it", "[app]") {
    BotHands hands(SEED);
    Devices devices;
    std::uint64_t ms = 0;
    for (; !devices.down(Key::SPACE); ms += FRAME_MS) {
        REQUIRE(ms < TURN_MS);
        hands.play(ms, true, devices);
    }

    const std::uint32_t shots = devices.presses(Key::SPACE);
    for (const std::uint64_t until = ms + TURN_MS; ms < until; ms += FRAME_MS) {
        hands.play(ms, false, devices);
        REQUIRE(held(devices) == Held{});
    }

    CHECK(devices.presses(Key::SPACE) == shots);
}

TEST_CASE("the same seed plays the same turns, and another seed others", "[app]") {
    const auto turns = [](std::uint32_t seed) {
        BotHands hands(seed);
        Devices devices;
        std::vector<Held> frames = turn_of(hands, devices, 0);
        hands.play(TURN_MS, false, devices);
        const std::vector<Held> next = turn_of(hands, devices, 2 * TURN_MS);
        CHECK(next != frames);
        frames.insert(frames.end(), next.begin(), next.end());
        return frames;
    };
    CHECK(turns(SEED) == turns(SEED));
    CHECK(turns(SEED) != turns(SEED + 1));
}

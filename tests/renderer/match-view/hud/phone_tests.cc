// SPDX-License-Identifier: GPL-3.0-or-later
// wh::renderer::match_view's phone and network-break sign: a chat line rings
// the phone, it slides down while it rings and up after, on the side the
// cursors leaned; the sign slides in from the right.
#include <wh/renderer/match_view/hud/phone.hh>

#include <catch2/catch_test_macros.hpp>

#include <array>
#include <cstdint>
#include <limits>

using wh::math::Fixed;
using wh::renderer::match_view::EngineSlew;
using wh::renderer::match_view::Phone;

namespace {

// A frame of 0.02 s: a whole frame's slice, 0.15's least step and a share
// of 1 - e^-0.10536.
constexpr EngineSlew FRAME{.slice = 0x10000, .least = 9830, .decay = 6554};

}  // namespace

TEST_CASE("slew_toward moves by the larger of its least step and its share, and lands within one", "[phone]") {
    std::int32_t value = 0;
    CHECK(wh::renderer::match_view::slew_toward(0, value, 10, 0x8000));
    CHECK(value == 0);
    CHECK_FALSE(wh::renderer::match_view::slew_toward(1000, value, 10, 0x8000));
    CHECK(value == 500);
    CHECK_FALSE(wh::renderer::match_view::slew_toward(1000, value, 400, 0x1000));
    CHECK(value == 900);
    CHECK_FALSE(wh::renderer::match_view::slew_toward(1000, value, 400, 0x1000));
    CHECK(value == 1000);
    CHECK_FALSE(wh::renderer::match_view::slew_toward(-1000, value, 100, 0));
    CHECK(value == 900);
    // The distance wraps as WA.exe's does.
    value = std::numeric_limits<std::int32_t>::min();
    CHECK_FALSE(wh::renderer::match_view::slew_toward(1, value, 0, 0x10000));
}

TEST_CASE("a chat line rings the phone when it is for everyone, a group or this player", "[phone]") {
    const auto rings = [](std::int32_t sender, std::int32_t target) {
        Phone phone;
        phone.hear_chat(sender, target, 12);
        return phone.ringing() == Phone::RING_TIME;
    };
    CHECK(rings(0, -1));
    CHECK(rings(0, 16));
    CHECK(rings(0, 21));
    CHECK(rings(12, 3));
    CHECK(rings(0, 12));
    CHECK_FALSE(rings(0, 22));
    CHECK_FALSE(rings(0, 15));
    CHECK_FALSE(rings(1, 2));
}

TEST_CASE("a step's chat lines ring it; other commands and lines for others do not", "[phone]") {
    using wh::sim::Command;
    using wh::sim::MessageId;
    Phone phone;
    const std::array<Command, 3> quiet{Command{.id = MessageId::FRAME, .payload = {0, 0, -1}, .size = 12},
                                       Command{.id = MessageId::CHAT, .payload = {0, 0}, .size = 8},
                                       Command{.id = MessageId::CHAT, .payload = {0, 0, 3, 0}, .size = 16}};
    phone.hear(quiet, 12);
    CHECK(phone.ringing() == 0);
    const std::array<Command, 1> line{Command{.id = MessageId::CHAT, .payload = {0, 0, -1, 0}, .size = 16}};
    phone.hear(line, 12);
    CHECK(phone.ringing() == Phone::RING_TIME);
    // The line shut, or the history's key, hushes it.
    phone.hush();
    CHECK(phone.ringing() == 0);
}

TEST_CASE("while it rings the phone slides down; once the ringing runs out it slides up", "[phone]") {
    Phone phone;
    phone.timing(FRAME, false);
    CHECK(phone.slide() == 0);
    phone.hear_chat(0, -1, 12);
    phone.timing(FRAME, false);
    CHECK(phone.ringing() == Phone::RING_TIME - 0x10000);
    CHECK(phone.slide() == 9830);
    // Kept back, it goes up again though it rings.
    phone.timing(FRAME, true);
    CHECK(phone.slide() == 0);
    // A frame longer than the ringing left ends it.
    phone.timing({.slice = Phone::RING_TIME, .least = 0x10000, .decay = 0}, false);
    CHECK(phone.ringing() == 0);
    CHECK(phone.slide() == 0);
}

TEST_CASE("the sign and the phone are drawn from the screen's middle", "[phone]") {
    Phone phone;
    // Out of sight: only the sign, far right, its phase every 50 frames in a
    // word.
    auto drawn = phone.sprites(1280, 720, 0x10000 * 100, 0, false, 0);
    REQUIRE(drawn[0].has_value());
    CHECK(drawn[0].value().sprite == 595);
    CHECK(drawn[0].value().x == Fixed::from_int(672));
    CHECK(drawn[0].value().y == Fixed::from_int(16 - 360));
    CHECK(drawn[0].value().phase == ((0x10000 * 100 / 50) & 0xFFFF));
    CHECK_FALSE(drawn[1].has_value());
    CHECK(phone.side() == -1);
    // Slid in by its slide, the sign by 1.0 moves 64 left.
    drawn = phone.sprites(1280, 720, 0, 0, false, 0x10000);
    CHECK(drawn[0].value().x == Fixed::from_int(608));
    phone.hear_chat(0, -1, 12);
    phone.timing(FRAME, false);
    drawn = phone.sprites(1280, 720, 5000, 200, false, 0);
    REQUIRE(drawn[1].has_value());
    CHECK(drawn[1].value().sprite == 70);
    CHECK(drawn[1].value().x == Fixed::from_int(-605));
    CHECK(drawn[1].value().y == Fixed::from_raw((70 * 9830) - (395 << 16)));
    CHECK(drawn[1].value().phase == 100);
    // The side is kept while it is out; the frontend may disable it.
    CHECK(phone.side() == -1);
    CHECK_FALSE(phone.sprites(1280, 720, 0, 0, true, 0)[1].has_value());
    // Back up, it takes the lean's side again.
    Phone right;
    static_cast<void>(right.sprites(640, 480, 0, 200, false, 0));
    CHECK(right.side() == 1);
}

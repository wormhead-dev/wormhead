// SPDX-License-Identifier: GPL-3.0-or-later
// The payload codec (messages/payload.hh): a layout reads the words it names
// and writes them back in place, and a message relabelled keeps its words.
#include <wh/sim/messages/blast_message.hh>
#include <wh/sim/messages/crate_bonus.hh>
#include <wh/sim/messages/crate_collected.hh>
#include <wh/sim/messages/earthquake.hh>
#include <wh/sim/messages/explosion_hit.hh>
#include <wh/sim/messages/flash.hh>
#include <wh/sim/messages/health_drop.hh>
#include <wh/sim/messages/health_lost.hh>
#include <wh/sim/messages/message.hh>
#include <wh/sim/messages/payload.hh>
#include <wh/sim/messages/poisoned.hh>
#include <wh/sim/messages/push.hh>
#include <wh/sim/messages/rain.hh>
#include <wh/sim/messages/set_cursor_way.hh>
#include <wh/sim/messages/set_target_handle.hh>
#include <wh/sim/messages/set_wind_target.hh>
#include <wh/sim/messages/signal.hh>
#include <wh/sim/messages/status_line.hh>
#include <wh/sim/messages/target_choice.hh>
#include <wh/sim/messages/team_header.hh>
#include <wh/sim/messages/team_message.hh>
#include <wh/sim/messages/turn_time_extended.hh>
#include <wh/sim/messages/utility_effect.hh>
#include <wh/sim/messages/water_rise.hh>
#include <wh/sim/messages/weapon_choice.hh>
#include <wh/sim/messages/weapon_put_away.hh>
#include <wh/sim/messages/weapon_setting.hh>
#include <wh/sim/messages/weapon_used.hh>
#include <wh/sim/messages/worm_message.hh>

#include <catch2/catch_template_test_macros.hpp>
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <tuple>

using namespace wh::sim;

namespace {

// Every layout so far; each one's words round-trip below.
using Layouts =
    std::tuple<Explosion, ExplosionWarning, ExplosionHit, TeamHeader, WormDone, HealthLost, WeaponUsed, WeaponPutAway,
               KeyPressed, StatusLine, Poisoned, SelectWeapon, WeaponScan, SetFuse, SetCount, SetBounce, SetTarget,
               TargetScan, SwitchWorm, SetWindTarget, WaterRise, HealthDrop, Flash, Rain, Earthquake, TurnTimeExtended,
               UtilityEffect, SetTargetHandle, SetCursorWay, CrateBonus, CrateCollected, Push>;

// A payload whose every byte is different, so a word read from the wrong
// place shows.
Payload distinct_words() {
    Payload payload{};
    for (std::size_t index = 0; index < payload.size(); ++index) {
        payload[index] = static_cast<std::int32_t>(0x01020304u * static_cast<std::uint32_t>(index + 1));
    }

    return payload;
}

}  // namespace

TEMPLATE_LIST_TEST_CASE("a payload layout writes back the words it reads", "[messages]", Layouts) {
    const Payload words = distinct_words();
    const auto decoded = decode<TestType>(Message{.id = MessageId::CONTROL_SPACER, .payload = words});
    const Payload encoded = encode(decoded);
    const auto count = sizeof(TestType) / sizeof(std::int32_t);
    CHECK(std::ranges::equal(std::span(encoded).first(count), std::span(words).first(count)));
    CHECK(std::ranges::all_of(std::span(encoded).subspan(count), [](std::int32_t word) { return word == 0; }));
}

TEMPLATE_LIST_TEST_CASE("a payload layout reads zeros from a message without words", "[messages]", Layouts) {
    CHECK(decode<TestType>(Message{.id = MessageId::CONTROL_SPACER}) == TestType{});
}

TEST_CASE("a payload word past the end of the message reads 0", "[messages]") {
    const std::array<std::int32_t, 3> words{1, 0x20000, 0x30000};
    const auto blast = decode<Explosion>(Message{.id = MessageId::EXPLOSION, .payload = words});
    CHECK(blast.kind == BlastKind::PLAIN);
    CHECK(blast.x.raw() == 0x20000);
    CHECK(blast.y.raw() == 0x30000);
    CHECK(blast.push_percent == 0);
    CHECK(blast.team == 0);
}

TEST_CASE("encode puts a layout's words first and zeros after", "[messages]") {
    const Payload payload = encode(ExplosionHit{.hit_percent = 42});
    CHECK(payload[0] == 42);
    CHECK(std::ranges::all_of(std::span(payload).subspan(1), [](std::int32_t word) { return word == 0; }));
    static_assert(encode(ExplosionHit{.hit_percent = 7})[0] == 7);
    static_assert(decode<ExplosionHit>(Message{.id = MessageId::EXPLOSION_HIT}).hit_percent == 0);
}

TEST_CASE("a message without words is the whole buffer of zeros", "[messages]") {
    const Payload payload = encode(Poison{});
    CHECK(std::ranges::all_of(payload, [](std::int32_t word) { return word == 0; }));
}

TEST_CASE("a message relabelled keeps its sender, words and byte count", "[messages]") {
    const std::array<std::int32_t, 2> words{3, 4};
    const Message original{.id = MessageId::SURRENDER, .sender = ObjectId{5}, .payload = words, .size = 8};
    const Message passed_on = relabelled(original, MessageId::LEAVE_WATER);
    CHECK(passed_on.id == MessageId::LEAVE_WATER);
    CHECK(passed_on.sender == ObjectId{5});
    CHECK(passed_on.payload.data() == words.data());
    CHECK(passed_on.payload.size() == 2);
    CHECK(passed_on.size == 8);
}

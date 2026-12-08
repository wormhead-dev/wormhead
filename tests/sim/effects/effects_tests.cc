// SPDX-License-Identifier: GPL-3.0-or-later
#include <effects/effects.hh>

#include <wh/math/random.hh>
#include <wh/sim/events/effects_thrown.hh>

#include <support/test_match.hh>

#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <string>
#include <vector>

using namespace wh::sim;
using testing::TestMatch;
using wh::math::Fixed;

namespace {

// The secondary generator's state after `draws` plain steps from `start`.
std::uint32_t after_secondary(std::uint32_t start, int draws) {
    wh::math::Lcg random(start);

    for (int draw = 0; draw < draws; ++draw) {
        random.next();
    }

    return random.state();
}

std::uint32_t after_match(std::uint32_t start, std::uint32_t frame, int draws) {
    wh::math::MatchRandom random(start);

    for (int draw = 0; draw < draws; ++draw) {
        random.next(frame);
    }

    return random.state();
}

TestMatch fresh_match() {
    TestMatch match({1});
    match.state.data.random.secondary_random = 0x1234;
    return match;
}

void embers(TestMatch& match, std::int32_t count) {
    match.call(match.root, [&](auto&, MatchDelivery& delivery) {
        throw_embers(delivery, Fixed::from_int(10), Fixed::from_int(20), count, 0x50002);
    });
}

void rings(TestMatch& match, BlastKind kind, std::int32_t size) {
    match.call(match.root, [&](auto&, MatchDelivery& delivery) {
        throw_rings(delivery, kind, Fixed::from_int(30), Fixed::from_int(40), size);
    });
}

}  // namespace

TEST_CASE("each ember draws four times, told with the generator before them", "[effects]") {
    TestMatch match = fresh_match();
    embers(match, 3);
    CHECK(match.state.data.random.secondary_random == after_secondary(0x1234, 12));
    embers(match, -1);
    CHECK(match.state.data.random.secondary_random == after_secondary(0x1234, 12));
    const std::vector<EmbersThrown> told = match.events.told<EmbersThrown>();
    REQUIRE(told.size() == 2);
    CHECK(told[0] == EmbersThrown{.x = Fixed::from_int(10),
                                  .y = Fixed::from_int(20),
                                  .count = 3,
                                  .scale = 0x50002,
                                  .secondary_random = 0x1234});
    CHECK(told[1].count == -1);
    CHECK(told[1].secondary_random == after_secondary(0x1234, 12));
}

TEST_CASE("the rings of smoke draw once a puff", "[effects]") {
    TestMatch match = fresh_match();
    // A worm's death: size 5, two rings of three.
    rings(match, BlastKind::PUFF, 5);
    CHECK(match.state.data.random.secondary_random == after_secondary(0x1234, 6));
    // No puffs below a size of -20; the guns' kinds draw nothing more.
    match = fresh_match();
    rings(match, BlastKind::MINIGUN, -40);
    CHECK(match.state.data.random.secondary_random == 0x1234u);
    // A plain explosion below 40 has no word.
    match = fresh_match();
    rings(match, BlastKind::PLAIN, 39);
    CHECK(match.state.data.random.secondary_random == after_secondary(0x1234, 12));
    const std::vector<SmokeThrown> told = match.events.told<SmokeThrown>();
    REQUIRE(told.size() == 1);
    CHECK(told[0] == SmokeThrown{.kind = BlastKind::PLAIN,
                                 .x = Fixed::from_int(30),
                                 .y = Fixed::from_int(40),
                                 .size = 39,
                                 .secondary_random = 0x1234,
                                 .word = SmokeThrown::NO_WORD});
}

TEST_CASE("a plain explosion of size 40 draws its word from the bags", "[effects]") {
    TestMatch match = fresh_match();
    ShuffleBag& bag = match.state.data.random.bags[8];
    bag.entries[0] = 5;
    bag.entries[1] = 6;
    bag.remaining = 2;
    rings(match, BlastKind::PLAIN, 40);
    const std::uint32_t roll = after_secondary(0x1234, 15);
    CHECK(match.state.data.random.secondary_random == roll);
    const std::uint32_t token = (roll & 0xFFFF) % 2 == 0 ? 5 : 6;
    CHECK(bag.remaining == 1);
    CHECK(match.state.data.random.bags[9].remaining == 1);
    CHECK(match.state.data.random.bags[9].entries[0] == token);
    CHECK(bag.entries[0] == 11 - token);
    const std::vector<SmokeThrown> told = match.events.told<SmokeThrown>();
    REQUIRE(told.size() == 1);
    CHECK(told[0].word == static_cast<std::int32_t>(token));
}

TEST_CASE("an empty or broken word bag is reported", "[effects]") {
    TestMatch match = fresh_match();
    rings(match, BlastKind::PLAIN, 40);
    REQUIRE(match.state.unported.parts.size() == 1);
    CHECK(std::string(match.state.unported.parts[0]) == "a division WA.exe faults on (an empty shuffle bag)");
    CHECK(match.events.told<SmokeThrown>().at(0).word == SmokeThrown::NO_WORD);

    for (const auto& [left, drawn] : {std::pair{-1, 0}, std::pair{101, 0}, std::pair{1, -1}, std::pair{1, 100}}) {
        TestMatch broken = fresh_match();
        broken.state.data.random.bags[8].remaining = left;
        broken.state.data.random.bags[9].remaining = drawn;
        rings(broken, BlastKind::PLAIN, 40);
        REQUIRE(broken.state.unported.parts.size() == 1);
        CHECK(std::string(broken.state.unported.parts[0]) == "a shuffle bag count out of range");
        CHECK(broken.events.told<SmokeThrown>().at(0).word == SmokeThrown::NO_WORD);
    }
}

TEST_CASE("a hit worm sheds particles across the line from the explosion", "[effects]") {
    const auto shed = [](TestMatch& match, std::int32_t hit, std::int32_t from_y) {
        match.call(match.root, [&](auto&, MatchDelivery& delivery) {
            shed_particles(delivery, hit, Fixed::from_int(10), Fixed::from_int(10), Fixed::from_int(10),
                           Fixed::from_int(from_y));
        });
    };
    const auto fresh_shed = [] {
        TestMatch match({1});
        match.state.data.random.match_random = 0x5678;
        match.state.data.frame.frame = 77;
        match.state.settings.hit_particles = 25;
        match.state.world.water.gravity = 0x1000;
        return match;
    };
    // A hit of 100: 100 * 25 / 500 = 5 a side, eleven particles, five draws each.
    TestMatch match = fresh_shed();
    shed(match, 100, 20);
    CHECK(match.state.data.random.match_random == after_match(0x5678, 77, 55));
    const std::vector<ParticlesShed> told = match.events.told<ParticlesShed>();
    REQUIRE(told.size() == 1);
    CHECK(told[0] == ParticlesShed{.x = Fixed::from_int(10),
                                   .y = Fixed::from_int(10),
                                   .dx = Fixed::from_int(0),
                                   .dy = Fixed::from_int(-1),
                                   .hit = 100,
                                   .spread = 5,
                                   .jitter = true,
                                   .second_sprite = false,
                                   .gravity = 0x1000,
                                   .match_random = 0x5678,
                                   .frame = 77});
    // Below logic version -2 hit / 20 a side, three draws each.
    match = fresh_shed();
    match.state.settings.logic_version = -3;
    match.state.data.random.particle_event_variant = 1;
    shed(match, 100, 20);
    CHECK(match.state.data.random.match_random == after_match(0x5678, 77, 33));
    CHECK(match.events.told<ParticlesShed>().at(0).spread == 5);
    CHECK_FALSE(match.events.told<ParticlesShed>().at(0).jitter);
    CHECK(match.events.told<ParticlesShed>().at(0).second_sprite);
    // Nothing for a hit of 2, or at the explosion's centre.
    match = fresh_shed();
    shed(match, 2, 20);
    shed(match, 50, 10);
    CHECK(match.state.data.random.match_random == 0x5678u);
    CHECK(match.events.told<ParticlesShed>().empty());
}

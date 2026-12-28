// SPDX-License-Identifier: GPL-3.0-or-later
// The objects' own random numbers in the rounds of an online Immediate match,
// and the match's own generator everywhere else.
#include <match/draws.hh>
#include <match/object_random.hh>

#include <wh/math/random.hh>
#include <wh/sim/checksum/match_checksum.hh>
#include <wh/sim/reload.hh>
#include <wh/sim/state/round_gate.hh>
#include <wh/sim/state/state_stream.hh>
#include <wh/sim/state/wormhead_rules.hh>

#include <support/test_match.hh>

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <vector>

using namespace wh::sim;
using wh::sim::testing::TestMatch;

namespace {

constexpr std::uint32_t MATCH_SEED = 0x1234;

// Two teams in an online Immediate match, before its first round.
TestMatch online_match() {
    TestMatch match({1, 1});
    match.state.settings.logic_version = WORMHEAD_LOGIC_VERSION;
    match.state.wormhead_rules =
        WormheadRules{.turn_mode = WormheadTurnMode::SIMULTANEOUS, .turn_end = WormheadTurnEndPolicy::IMMEDIATE};
    match.state.setup.network = true;
    match.state.data.random.match_random = MATCH_SEED;
    return match;
}

// What `object` draws next while it is handled.
std::uint32_t draw(TestMatch& match, ObjectId object) {
    std::uint32_t value = 0;
    match.call(object, [&](auto&, MatchDelivery& delivery) { value = draw_match_random(delivery.context()); });
    return value;
}

// Fills the first pair of bags: `left` tokens still to come, `drawn` ones out.
void fill_bags(TestMatch& match, const std::vector<std::uint32_t>& left, const std::vector<std::uint32_t>& drawn) {
    auto& bags = match.state.data.random.bags;
    std::ranges::copy(left, bags[0].entries.begin());
    bags[0].remaining = static_cast<std::int32_t>(left.size());
    std::ranges::copy(drawn, bags[1].entries.begin());
    bags[1].remaining = static_cast<std::int32_t>(drawn.size());
}

std::uint32_t draw_token(TestMatch& match, ObjectId object, std::uint16_t roll) {
    std::uint32_t token = 0;
    match.call(object, [&](auto&, MatchDelivery& delivery) { token = draw_from_bag(delivery.context(), 0, roll); });
    return token;
}

}  // namespace

TEST_CASE("in a round what one worm draws never changes another's luck", "[object random]") {
    TestMatch alone = online_match();
    give_objects_random(alone.state);
    TestMatch together = alone;
    const std::uint32_t generator = alone.state.data.random.match_random;
    CHECK(generator != MATCH_SEED);

    for (int turn = 0; turn < 3; ++turn) {
        const std::uint32_t other = draw(together, together.worm_id(2, 1));
        const std::uint32_t own = draw(together, together.worm_id(1, 1));
        CHECK(own == draw(alone, alone.worm_id(1, 1)));
        CHECK(own != other);
    }

    CHECK(together.state.data.random.match_random == generator);
}

TEST_CASE("without rounds every object draws from the match's generator", "[object random]") {
    TestMatch match({1, 1});
    match.state.data.random.match_random = MATCH_SEED;
    wh::math::MatchRandom expected(MATCH_SEED);
    CHECK(draw(match, match.worm_id(1, 1)) == expected.next(match.state.data.frame.frame));
    CHECK(draw(match, match.worm_id(2, 1)) == expected.next(match.state.data.frame.frame));
    CHECK(match.state.data.random.match_random == expected.state());
    CHECK(match.state.handled_object == NO_OBJECT);
    CHECK(snapshot_object_random(match.state).empty());

    // An online match draws from it too until its first round opens.
    TestMatch waiting = online_match();
    wh::math::MatchRandom before(MATCH_SEED);
    CHECK(draw(waiting, waiting.worm_id(1, 1)) == before.next(waiting.state.data.frame.frame));
    CHECK(waiting.state.data.random.match_random == before.state());
}

TEST_CASE("a new object's numbers come from the object that made it", "[object random]") {
    TestMatch match = online_match();
    give_objects_random(match.state);
    TestMatch other = match;
    draw(other, other.worm_id(2, 1));

    const auto fired = [](TestMatch& from, ObjectId maker) {
        ObjectId shot = NO_OBJECT;
        from.call(maker, [&](auto&, MatchDelivery& delivery) {
            shot = add_object(delivery.context(), from.root, Projectile{});
        });
        return from.state.objects.at(shot).random;
    };
    const std::optional<std::uint32_t> shot = fired(match, match.worm_id(1, 1));
    REQUIRE(shot.has_value());
    CHECK(fired(other, other.worm_id(1, 1)) == shot);
    CHECK(fired(match, match.worm_id(1, 1)) != shot);

    // Made while nothing is handled, before the first round opens, or in a match
    // without rounds, it has none.
    const ObjectId loose = add_object(match.state, match.root, Projectile{});
    CHECK_FALSE(match.state.objects.at(loose).random.has_value());
    CHECK(match.state.objects.at(loose).owner == match.root);
    TestMatch waiting = online_match();
    CHECK_FALSE(fired(waiting, waiting.worm_id(1, 1)).has_value());
    TestMatch original({1, 1});
    original.state.data.random.match_random = MATCH_SEED;
    CHECK_FALSE(fired(original, original.worm_id(1, 1)).has_value());
    CHECK(original.state.data.random.match_random == MATCH_SEED);
}

TEST_CASE("in a round a worm's pick leaves the match's bags as they were", "[object random]") {
    TestMatch match = online_match();
    give_objects_random(match.state);
    fill_bags(match, {10, 11}, {12});
    const ObjectId worm = match.worm_id(1, 1);
    CHECK(draw_token(match, worm, 0) == 10);
    CHECK(draw_token(match, worm, 1) == 11);
    CHECK(draw_token(match, worm, 2) == 12);
    CHECK(draw_token(match, worm, 3) == 10);
    CHECK(match.state.data.random.bags[0].remaining == 2);
    CHECK(match.state.data.random.bags[1].remaining == 1);

    // The manager's own picks, between the rounds, still take them out.
    CHECK(draw_token(match, match.root, 0) == 10);
    CHECK(match.state.data.random.bags[0].remaining == 1);
    CHECK(match.state.data.random.bags[1].remaining == 2);
}

TEST_CASE("a team's rain and crates fall by the team's own numbers", "[object random]") {
    TestMatch match = online_match();
    CHECK(object_of_team(match.state, 2) == match.teams[1]);
    CHECK(object_of_team(match.state, 5) == NO_OBJECT);
    match.state.handled_object = match.root;
    CHECK(object_of_team(match.state, 5) == match.root);
}

TEST_CASE("a saved match keeps every object's numbers", "[object random]") {
    TestMatch match = online_match();
    give_objects_random(match.state);
    const StateImage saved = write_state(match.state);
    const std::uint32_t checksum = match_checksum(match.state);
    CHECK(saved.object_random.size() == match.state.objects.size());
    CHECK(std::ranges::all_of(saved.object_random, [](const auto& own) { return own.has_value(); }));

    const std::uint32_t next = draw(match, match.worm_id(2, 1));
    CHECK(match_checksum(match.state) != checksum);
    CHECK_FALSE(write_state(match.state) == saved);
    REQUIRE_FALSE(reload(match.state, saved).has_value());
    CHECK(match_checksum(match.state) == checksum);
    CHECK(write_state(match.state) == saved);

    // The same worm draws the same again.
    std::vector<ObjectId> objects;
    match.state.objects.visit([&](ObjectId id) { objects.push_back(id); });
    const auto worm = std::ranges::find_if(objects, [&](ObjectId id) {
        const auto* const found = match.state.objects.find(id);
        const auto* const kind = found != nullptr ? std::get_if<Worm>(&found->kind) : nullptr;
        return kind != nullptr && kind->block.team == 2;
    });
    REQUIRE(worm != objects.end());
    CHECK(draw(match, *worm) == next);
}

TEST_CASE("saved numbers for fewer objects leave the rest as they are", "[object random]") {
    TestMatch match = online_match();
    give_objects_random(match.state);
    const ObjectRandom before = snapshot_object_random(match.state);
    const std::vector<std::optional<std::uint32_t>> first{std::nullopt};
    restore_object_random(match.state, first);
    const ObjectRandom after = snapshot_object_random(match.state);
    REQUIRE(after.size() == before.size());
    CHECK_FALSE(after.front().has_value());
    CHECK(std::ranges::equal(std::span(after).subspan(1), std::span(before).subspan(1)));
    CHECK(object_random_checksum(after) != object_random_checksum(before));
    CHECK(object_random_checksum({}) == 0);
}

// SPDX-License-Identifier: GPL-3.0-or-later
// What the match tells its observer (match_observer.hh): each family of
// events, told once where WA.exe acts, before what it causes.
#include <manager/turn.hh>
#include <world/explosions.hh>
#include <worms/worm_actions.hh>

#include <wh/sim/events/match_event.hh>

#include <support/raw_payload.hh>
#include <support/test_match.hh>

#include <catch2/catch_test_macros.hpp>

#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <type_traits>
#include <variant>
#include <vector>

using namespace wh::sim;
using wh::math::Fixed;
using wh::sim::testing::TestMatch;

namespace {

// The manager hears a message with these words, from nobody.
void tell(TestMatch& match, MessageId id, std::initializer_list<std::int32_t> words) {
    const Payload payload = payload_of(words);
    match.deliver(match.root, Message{.id = id, .payload = payload, .size = PAYLOAD_SIZE});
}

// Runs f(manager, delivery) as the manager's handler would.
template <typename F>
void as_manager(TestMatch& match, const F& f) {
    match.call(match.root, [&](auto& object, MatchDelivery& delivery) {
        if constexpr (std::is_same_v<std::remove_cvref_t<decltype(object)>, Manager>) {
            f(object, delivery);
        }
    });
}

// The index of the first event of kind T, or the count when there is none.
template <typename T>
std::size_t first_of(const testing::EventLog& log) {
    for (std::size_t index = 0; index < log.events.size(); ++index) {
        if (std::holds_alternative<T>(log.events[index])) {
            return index;
        }
    }

    return log.events.size();
}

}  // namespace

TEST_CASE("a worm's lost health is told as the manager is told", "[events]") {
    TestMatch match({1, 1});
    match.manager().turn.last_team = 2;
    match.manager().turn.last_worm = 1;
    Worm& worm = match.worm(1, 1);
    match.call(match.worm_id(1, 1),
               [&](auto&, MatchDelivery& delivery) { spend_health(worm, 30, false, 1, delivery); });
    CHECK(match.events.told<HealthLost>() ==
          std::vector<HealthLost>{HealthLost{.team = 1, .worm = 1, .amount = 30, .counts = 1}});
}

TEST_CASE("a turn's start and end are told in order", "[events]") {
    TestMatch match({1, 1});
    as_manager(match, [](Manager& manager, MatchDelivery& delivery) { start_turn(manager, delivery, 1); });
    CHECK(match.events.told<TurnStarts>() == std::vector<TurnStarts>{TurnStarts{.team = 1}});
    CHECK(match.events.told<TurnStarted>() == std::vector<TurnStarted>{TurnStarted{.team = 1}});
    CHECK(first_of<TurnStarts>(match.events) < first_of<TurnStarted>(match.events));
    match.events.events.clear();
    as_manager(match, [](Manager& manager, MatchDelivery& delivery) { end_turn(manager, delivery); });
    CHECK(match.events.told<TurnEnds>() == std::vector<TurnEnds>{TurnEnds{.team = 1}});
    CHECK(match.events.told<RetreatEnds>() == std::vector<RetreatEnds>{RetreatEnds{.team = 1}});
    CHECK(first_of<TurnEnds>(match.events) < first_of<RetreatEnds>(match.events));
}

TEST_CASE("an explosion's effects are told with the draws they will make", "[events]") {
    TestMatch match({1});
    const std::uint32_t before = match.state.data.random.secondary_random;
    match.call(match.worm_id(1, 1), [&](auto&, MatchDelivery& delivery) {
        explode(delivery, Fixed::from_int(400), Fixed::from_int(300), 100, 30, 0, 1);
    });
    const std::vector<ExplosionEffects> effects = match.events.told<ExplosionEffects>();
    REQUIRE(effects.size() == 1);
    CHECK(effects[0].cause == MessageId::EXPLOSION);
    CHECK(effects[0].blast == Explosion{.kind = BlastKind::PLAIN,
                                        .x = Fixed::from_int(400),
                                        .y = Fixed::from_int(300),
                                        .push_percent = 100,
                                        .strength = 30,
                                        .reports = 0,
                                        .team = 1});
    CHECK(effects[0].secondary_random == before);
    CHECK(effects[0].crater_radius == 30);  // the strength at movement speed 1
}

TEST_CASE("a line that joins the board is told with its place; a full board tells nothing", "[events]") {
    TestMatch match({1});
    tell(match, MessageId::STATUS_LINE, {0, 0, 0, 0, 23});
    CHECK(match.events.told<LineQueued>() ==
          std::vector<LineQueued>{LineQueued{.line = StatusLine{.kind = 23}, .slot = 0}});

    for (int line = 0; line < 30; ++line) {
        tell(match, MessageId::STATUS_LINE, {0, 0, 0, 0, 23});
    }

    // The board holds 19 lines (its head never meets its tail): the rest are dropped.
    CHECK(match.events.told<LineQueued>().size() == 19);
}

TEST_CASE("the scheme's events are told as the manager takes them", "[events]") {
    TestMatch match({1});
    tell(match, MessageId::FLASH, {3});
    tell(match, MessageId::RAIN, {5, 400, 12, 7});
    tell(match, MessageId::EARTHQUAKE, {4, 2});
    CHECK(match.events.told<Flash>() == std::vector<Flash>{Flash{.seconds = 3}});
    CHECK(match.events.told<Rain>() ==
          std::vector<Rain>{Rain{.count = 5, .interval_ms = 400, .weapon = Weapon::HANDGUN, .parameter = 7}});
    CHECK(match.events.told<Earthquake>() == std::vector<Earthquake>{Earthquake{.seconds = 4, .active_team = 2}});
}

TEST_CASE("a crate ping is told once, while the team's crate is unpinged", "[events]") {
    TestMatch match({1});

    for (int ping = 0; ping < 2; ++ping) {
        const Payload payload = payload_of({1});
        match.deliver(match.teams[0], Message{.id = MessageId::CRATE_PINGED, .payload = payload, .size = 4});
    }

    CHECK(match.events.told<CratePinged>() == std::vector<CratePinged>{CratePinged{.team = 1}});
    // Told by no entity, it beeps nowhere.
    CHECK(match.events.told<SoundQueued>().empty());
}

TEST_CASE("a homing shot's lock-on beeps once from the shot, while the team's crate is unpinged", "[events]") {
    TestMatch match({1});
    const ObjectId shot = match.worms[0][0];

    for (int ping = 0; ping < 2; ++ping) {
        const Payload payload = payload_of({1});
        match.deliver(match.teams[0],
                      Message{.id = MessageId::CRATE_PINGED, .sender = shot, .payload = payload, .size = 4});
    }

    const auto queued = match.events.told<SoundQueued>();
    REQUIRE(queued.size() == 1);
    CHECK(queued[0].sound == wh::ids::Sound{wh::ids::EffectSample::WEAPON_HOMING});
    CHECK(queued[0].priority == 8);
    CHECK(queued[0].source.from == Heard::OBJECT);
    CHECK(queued[0].source.object == shot);
}

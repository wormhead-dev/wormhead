// SPDX-License-Identifier: GPL-3.0-or-later
#include <manager/event_listener.hh>
#include <manager/lines.hh>
#include <world/explosions.hh>
#include <worms/worm.hh>

#include <wh/math/random.hh>
#include <wh/sim/events/line_queued.hh>
#include <wh/sim/events/sound.hh>
#include <wh/sim/messages/push.hh>
#include <wh/sim/state/rules.hh>
#include <wh/sim/state/wormhead_rules.hh>

#include <support/raw_payload.hh>
#include <support/test_match.hh>

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

using namespace wh::sim;
using testing::TestMatch;
using wh::math::Fixed;

namespace {

Payload blast_at(Fixed x, Fixed y, std::int32_t strength, std::int32_t team) {
    return payload_of({1, x.raw(), y.raw(), 100, strength, 0, team});
}

void hit(TestMatch& match, std::uint32_t team, std::uint32_t slot, const Payload& payload,
         MessageId id = MessageId::EXPLOSION) {
    Worm& worm = match.worm(team, slot);
    const Message message{.id = id, .payload = payload, .size = PAYLOAD_SIZE};
    match.call(match.worm_id(team, slot), [&](auto&, MatchDelivery& delivery) {
        hit_by_explosion(worm, message, delivery, worm.entity.block.x, worm.entity.block.y);
    });
}

}  // namespace

TEST_CASE("an explosion flings a worm and costs it health", "[worm death]") {
    TestMatch match({2, 1});
    const Worm& worm = match.worm(1, 1);
    const Fixed x = worm.entity.block.x;
    const Fixed y = worm.entity.block.y;
    // Ten pixels below it: a hit of 25 straight up.
    hit(match, 1, 1, blast_at(x, y + Fixed::from_int(10), 30, 2));
    CHECK(match.record(1, 1).health == 75);
    CHECK(match.record(1, 1).pending_damage == 25u);
    CHECK(worm.block.recent_hits == 25);
    CHECK(worm.entity.block.impulse_total == 0);
    CHECK(worm.entity.block.speed_y.raw() < 0);
    // Slower than 7 pixels a frame across both axes: flying, not tumbling.
    CHECK(state_of(worm) == WormState::FLYING);
    CHECK(worm.block.damage_taken == 25);
}

TEST_CASE("a sideways hit turns the worm to face its flight", "[worm death]") {
    TestMatch match({1});
    Worm& worm = match.worm(1, 1);
    worm.block.facing = 1;
    hit(match, 1, 1, blast_at(worm.entity.block.x + Fixed::from_int(10), worm.entity.block.y, 30, 0));
    CHECK(worm.entity.block.speed_x.raw() < -0x6666);
    CHECK(worm.block.facing == -1);
    hit(match, 1, 1, blast_at(worm.entity.block.x - Fixed::from_int(3), worm.entity.block.y, 100, 0));
    CHECK(worm.block.facing == 1);
    // Fast enough, it tumbles.
    CHECK(state_of(worm) == WormState::TUMBLING);
}

TEST_CASE("phasing, some states and swimming spare the worm the hit", "[worm death]") {
    TestMatch match({1, 1});
    Worm& worm = match.worm(1, 1);
    const Payload near = blast_at(worm.entity.block.x, worm.entity.block.y + Fixed::from_int(10), 30, 2);
    match.state.settings.enemy_phasing = Phasing::DAMAGE;
    hit(match, 1, 1, near);
    CHECK(match.record(1, 1).health == 100);
    match.state.settings.enemy_phasing = Phasing::NONE;
    match.state.settings.friendly_phasing = Phasing::DAMAGE;
    match.set_alliance(2, 0);
    hit(match, 1, 1, near);
    CHECK(match.record(1, 1).health == 100);
    match.state.settings.friendly_phasing = Phasing::NONE;

    for (const WormState state : {WormState::FALLEN, WormState::OFF_SIDE, WormState::DROWNING, WormState::KAMIKAZE,
                                  WormState::SUICIDE_BOMBER}) {
        worm.entity.block.state = std::to_underlying(state);
        hit(match, 1, 1, near);
        CHECK(match.record(1, 1).health == 100);
    }

    // A swimming worm is pushed but not hurt; before logic version 499 it
    // also loses its sideways speed.
    worm.entity.block.state = std::to_underlying(WormState::SWIMMING);
    worm.entity.block.speed_x = Fixed::from_int(1);
    match.state.settings.logic_version = 499;
    hit(match, 1, 1, near);
    CHECK(match.record(1, 1).health == 100);
    CHECK(worm.entity.block.speed_x == Fixed::from_int(1));
    CHECK(worm.entity.block.impulse_total == 0);
    match.state.settings.logic_version = 498;
    hit(match, 1, 1, near);
    CHECK(worm.entity.block.speed_x == Fixed());
}

TEST_CASE("a held impulse halves the hit and keeps the worm's state", "[worm death]") {
    TestMatch match({1});
    Worm& worm = match.worm(1, 1);
    worm.entity.block.halve_impulse = 1;
    match.state.settings.hit_refreshes_fall_damage = true;
    match.state.settings.fall_damage = 3;
    hit(match, 1, 1, blast_at(worm.entity.block.x, worm.entity.block.y + Fixed::from_int(10), 30, 0));
    // 25 / 2 + 1.
    CHECK(match.record(1, 1).health == 87);
    CHECK(worm.block.recent_hits == 25);
    CHECK(worm.block.fall_damage == 3u);
    CHECK(state_of(worm) == WormState::IDLE);
}

TEST_CASE("an old match flies a worm in state TELEPORTING before the push", "[worm death]") {
    TestMatch match({1});
    Worm& worm = match.worm(1, 1);
    match.state.settings.logic_version = 216;
    match.manager().turn.team = 1;
    match.manager().turn.worm = 1;
    worm.entity.block.state = std::to_underlying(WormState::TELEPORTING);
    // Out of reach: no hit, but the state changed first.
    hit(match, 1, 1, blast_at(worm.entity.block.x, worm.entity.block.y + Fixed::from_int(500), 30, 0));
    CHECK(state_of(worm) == WormState::FLYING);
    CHECK(match.record(1, 1).health == 100);
    // Any other state stays.
    worm.entity.block.state = std::to_underlying(WormState::IDLE);
    hit(match, 1, 1, blast_at(worm.entity.block.x, worm.entity.block.y + Fixed::from_int(500), 30, 0));
    CHECK(state_of(worm) == WormState::IDLE);
}

TEST_CASE("a worm flying its arc near a warning gets ready for the blast", "[worm death]") {
    TestMatch match({1});
    Worm& worm = match.worm(1, 1);
    EntityBlock& entity = worm.entity.block;
    hit(match, 1, 1, blast_at(entity.x, entity.y, 30, 0), MessageId::EXPLOSION_WARNING);
    CHECK(worm_state_of(entity) == WormState::IDLE);
    // An arc of two steps, eight pixels up each: the first point is 68
    // pixels from the blast, out of the 64 a strength of 30 reaches; the
    // second is 60.
    entity.projectile_physics = 1;
    entity.arc_steps = 2;
    worm.entity.arc = {{1, 0}, {1, 0}};
    entity.arc_a = entity.x;
    entity.arc_b = entity.y;
    hit(match, 1, 1, blast_at(entity.x, entity.y - Fixed::from_int(68), 30, 0), MessageId::EXPLOSION_WARNING);
    CHECK(worm_state_of(entity) == WormState::KNOCKED);
    // Past the arc, where the worm is now counts too.
    entity.state = std::to_underlying(WormState::IDLE);
    entity.projectile_physics = 1;
    entity.arc_steps = 2;
    worm.entity.arc = {{1, 0}, {1, 0}};
    entity.arc_a = entity.x;
    entity.arc_b = entity.y - Fixed::from_int(500);
    hit(match, 1, 1, blast_at(entity.x, entity.y + Fixed::from_int(20), 30, 0), MessageId::EXPLOSION_WARNING);
    CHECK(worm_state_of(entity) == WormState::KNOCKED);
    // Nothing near, nothing happens.
    entity.state = std::to_underlying(WormState::IDLE);
    hit(match, 1, 1, blast_at(entity.x + Fixed::from_int(300), entity.y, 30, 0), MessageId::EXPLOSION_WARNING);
    CHECK(worm_state_of(entity) == WormState::IDLE);
    // An arc shorter than its count is reported.
    entity.projectile_physics = 1;
    entity.arc_steps = 3;
    worm.entity.arc = {{1, 0}, {1, 0}};
    hit(match, 1, 1, blast_at(entity.x + Fixed::from_int(300), entity.y, 30, 0), MessageId::EXPLOSION_WARNING);
    CHECK(std::ranges::find(match.state.unported.parts,
                            std::string_view("an entity's planned arc shorter than its step count")) !=
          match.state.unported.parts.end());
}

TEST_CASE("a warning whose reach wraps to nothing readies no worm", "[worm death]") {
    TestMatch match({1});
    EntityBlock& entity = match.worm(1, 1).entity.block;
    entity.projectile_physics = 1;
    // (strength + 2) << 17 is 0 for a strength of -2.
    hit(match, 1, 1, blast_at(entity.x, entity.y, -2, 0), MessageId::EXPLOSION_WARNING);
    CHECK(worm_state_of(entity) == WormState::IDLE);
}

TEST_CASE("before logic version 153 an arc's distance that overflows counts as near", "[worm death]") {
    for (const std::int32_t version : {152, 153}) {
        TestMatch match({1});
        match.state.settings.logic_version = version;
        EntityBlock& entity = match.worm(1, 1).entity.block;
        entity.projectile_physics = 1;
        // A quarter of the coordinates' range away on both axes: the sum of
        // the distances wraps to the most negative value.
        entity.x = Fixed::from_raw(0x40000000);
        entity.y = Fixed::from_raw(0x40000000);
        hit(match, 1, 1, blast_at(Fixed(), Fixed(), 30, 0), MessageId::EXPLOSION_WARNING);
        CHECK(worm_state_of(entity) == (version < 153 ? WormState::KNOCKED : WormState::IDLE));
    }
}

TEST_CASE("an explosion that misses a worm whose arc passes near it readies the worm", "[worm death]") {
    TestMatch match({1});
    Worm& worm = match.worm(1, 1);
    EntityBlock& entity = worm.entity.block;
    entity.projectile_physics = 1;
    entity.arc_steps = 1;
    worm.entity.arc = {{1, 0}};
    // The arc's next point is where the blast is, 300 pixels on; the worm
    // itself is out of the blast's reach.
    entity.arc_a = entity.x + Fixed::from_int(300);
    entity.arc_b = entity.y;
    hit(match, 1, 1, blast_at(entity.arc_a, entity.arc_b, 30, 0));
    CHECK(worm_state_of(entity) == WormState::KNOCKED);
    CHECK(match.record(1, 1).health == 100);
    CHECK(worm.block.recent_hits == 0);
}

namespace {

// The worm's death explosion.
void blow(TestMatch& match, std::uint32_t team, std::uint32_t slot) {
    Worm& worm = match.worm(team, slot);
    match.call(match.worm_id(team, slot), [&](auto&, MatchDelivery& delivery) { blow_up(worm, delivery); });
}

bool noted(const TestMatch& match, std::string_view part) {
    return std::ranges::find(match.state.unported.parts, part) != match.state.unported.parts.end();
}

std::size_t gravestones(TestMatch& match) {
    std::size_t count = 0;

    for (const auto& node : match.state.objects) {
        if (!node.removed && std::holds_alternative<Gravestone>(node.kind)) {
            ++count;
        }
    }

    return count;
}

// The crates of weapons left in the match.
std::size_t weapons_crates(const TestMatch& match) {
    std::size_t count = 0;

    for (const auto& node : match.state.objects) {
        if (const auto* crate = std::get_if<Crate>(&node.kind);
            crate != nullptr && !node.removed && crate->block.contents.kind == CrateKind::WEAPONS) {
            ++count;
        }
    }

    return count;
}

bool left_crate(const TestMatch& match) { return weapons_crates(match) != 0; }

// Team 1's worm dies while the round goes on: the last alliance standing
// wins, and both teams still stand. Under the scheme's rule its alliance's
// weapons outlast it; the alliance has 2 of weapon 10.
TestMatch last_stand() {
    TestMatch match({1, 1});
    match.state.settings.win_condition = WinCondition::LAST_ALLIANCE;
    match.state.settings.last_worm_leaves_weapons = true;
    match.state.data.teams.inventories[0].counts[10] = 2;
    EventListener launcher{};
    launcher.keys = {.first = 0, .second = 25};
    match.state.objects.add(match.root, launcher);
    return match;
}

}  // namespace

TEST_CASE("a worm blows up 10 pixels below itself and leaves a gravestone", "[worm death]") {
    TestMatch match({1, 1});
    const Worm& worm = match.worm(1, 1);
    const Fixed x = worm.entity.block.x;
    const Fixed y = worm.entity.block.y;
    blow(match, 1, 1);
    // The manager heard the explosion (message EXPLOSION) where it went off.
    CHECK(match.manager().turn.active_worm_x == x);
    CHECK(match.manager().turn.active_worm_y == y + Fixed::from_int(10));
    // It caught the worm itself, 10 pixels away.
    CHECK(match.record(1, 1).health == 75);
    CHECK(gravestones(match) == 1u);
    CHECK_FALSE(left_crate(match));
    CHECK(match.state.data.frame.physics_countdown == 12);
    CHECK(match.state.transient.lose_control_timer == 12);
    // Puffs of smoke along its name, 24 pixels apart and 33 above it: a
    // name under 12 characters spreads one either side.
    const std::vector<SmokeThrown> puffs = match.events.told<SmokeThrown>();
    REQUIRE(puffs.size() == 1 + 3);  // the explosion's rings, then the three puffs
    for (std::size_t puff = 0; puff < 3; ++puff) {
        const SmokeThrown& thrown = puffs[1 + puff];
        CHECK(thrown.kind == BlastKind::PUFF);
        CHECK(thrown.size == 5);
        CHECK(thrown.x == x + Fixed::from_int((static_cast<std::int32_t>(puff) - 1) * 24));
        CHECK(thrown.y == y - Fixed::from_int(33));
    }
}

TEST_CASE("the last worm of an alliance with weapons left leaves them in a crate", "[worm death]") {
    TestMatch match = last_stand();
    blow(match, 1, 1);
    CHECK(gravestones(match) == 0u);
    REQUIRE(weapons_crates(match) == 1);

    for (const auto& node : match.state.objects) {
        if (const auto* crate = std::get_if<Crate>(&node.kind)) {
            const CrateContents& contents = crate->block.contents;
            CHECK(contents.left_by == 1);
            CHECK(contents.weapons.at(10) == 2);
        }
    }

    // The worm says it (list 1736) before the crate falls.
    const auto lines = match.events.told<LineQueued>();
    REQUIRE_FALSE(lines.empty());
    CHECK(lines.back().text.id == WEAPONS_LEFT_LIST);
}

TEST_CASE("a fallen alliance leaves both allies' shares in one weapons crate", "[worm death]") {
    TestMatch match({1, 1, 1, 1});
    match.state.settings.logic_version = WORMHEAD_LOGIC_VERSION;
    match.state.settings.win_condition = WinCondition::LAST_ALLIANCE;
    match.state.settings.last_worm_leaves_weapons = true;
    match.state.setup.network = true;
    match.state.wormhead_rules =
        WormheadRules{.turn_mode = WormheadTurnMode::SIMULTANEOUS, .turn_end = WormheadTurnEndPolicy::IMMEDIATE};
    match.set_alliance(2, 0);
    match.record(2, 1).control_state = WormState::DEAD;
    match.record(2, 1).health = 0;
    EventListener launcher{};
    launcher.keys = {.first = 0, .second = 25};
    match.state.objects.add(match.root, launcher);
    constexpr std::size_t WEAPON = 10;
    auto& shares = match.state.round_gate.shares;
    shares[0].emplace()[WEAPON] = 3;
    shares[1].emplace()[WEAPON] = 2;
    blow(match, 1, 1);
    REQUIRE(weapons_crates(match) == 1);
    for (const auto& node : match.state.objects) {
        if (const auto* crate = std::get_if<Crate>(&node.kind)) {
            CHECK(crate->block.contents.weapons.at(WEAPON) == 5);
        }
    }
    CHECK_FALSE(shares[0]);
    CHECK_FALSE(shares[1]);
    CHECK(match.state.data.teams.inventories[0].counts[WEAPON] == 5);
}

TEST_CASE("a gravestone it is, once the round is over or nothing is left to leave", "[worm death]") {
    const auto leaves_crate = [](auto change) {
        TestMatch match = last_stand();
        change(match);
        blow(match, 1, 1);
        CHECK(gravestones(match) == (left_crate(match) ? 0u : 1u));
        return left_crate(match);
    };
    CHECK_FALSE(leaves_crate([](TestMatch& match) { match.manager().turn.round_over = 1; }));
    // Without a win condition (0 is none) the round counts as over.
    CHECK_FALSE(
        leaves_crate([](TestMatch& match) { match.state.settings.win_condition = static_cast<WinCondition>(0); }));
    CHECK_FALSE(leaves_crate([](TestMatch& match) { match.state.settings.last_worm_leaves_weapons = false; }));
    CHECK_FALSE(leaves_crate([](TestMatch& match) { match.state.data.teams.inventories[0].counts[10] = 0; }));
}

TEST_CASE("a worm with others of its alliance still standing leaves a gravestone", "[worm death]") {
    TestMatch match({2, 1});
    match.state.settings.win_condition = WinCondition::LAST_ALLIANCE;
    match.state.settings.last_worm_leaves_weapons = true;
    match.state.data.teams.inventories[0].counts[10] = 2;
    blow(match, 1, 1);
    CHECK_FALSE(left_crate(match));
    CHECK(gravestones(match) == 1u);
}

TEST_CASE("the count of an alliance's worms stops at the roster's six teams and a team's eight worms", "[worm death]") {
    TestMatch match = last_stand();
    match.state.settings.team_count = 7;
    TeamRecord& record = match.state.data.teams.teams[0];
    record.worm_count = 9;

    for (std::size_t slot = 1; slot < record.worms.size(); ++slot) {
        record.worms[slot].control_state = WormState::DEAD;
    }

    blow(match, 1, 1);
    // Still the alliance's last worm standing.
    CHECK(left_crate(match));
}

TEST_CASE("from logic version 94 only weapons some other alliance has too are left", "[worm death]") {
    const auto leaves_crate = [](std::int32_t version) {
        TestMatch match = last_stand();
        match.state.settings.logic_version = version;
        // No other alliance has any weapon.
        match.state.data.teams.inventories[1].counts.fill(-1);
        blow(match, 1, 1);
        return left_crate(match);
    };
    CHECK_FALSE(leaves_crate(400));
    CHECK(leaves_crate(93));

    // The other alliances are looked at up to the sixth.
    TestMatch many = last_stand();
    many.state.settings.alliance_count = 7;
    blow(many, 1, 1);
    CHECK(left_crate(many));
}

TEST_CASE("before logic version 55 a weapon counts as left without any ammunition", "[worm death]") {
    for (const std::int32_t version : {54, 55}) {
        TestMatch match = last_stand();
        match.state.settings.logic_version = version;
        match.state.data.teams.inventories[0].counts[10] = 0;
        blow(match, 1, 1);
        CHECK(left_crate(match) == (version < 55));
    }
}

namespace {

// The effects' generator after worm (1, 1) named `name` blows up; the
// name is cut at the worm's 17 bytes, without a terminating zero if it
// fills them.
std::uint32_t effects_after(std::string_view name, bool& unterminated) {
    TestMatch match({1});
    Worm& worm = match.worm(1, 1);
    worm.block.name_text.fill(0);
    std::ranges::transform(name.substr(0, worm.block.name_text.size()), worm.block.name_text.begin(),
                           [](char letter) { return static_cast<std::uint8_t>(letter); });
    blow(match, 1, 1);
    unterminated = noted(match, "a worm name without its terminating zero");
    return match.state.data.random.secondary_random;
}

}  // namespace

TEST_CASE("smoke rises along the worm's name, a puff each side per 12 letters", "[worm death]") {
    bool unterminated = false;
    const std::uint32_t short_name = effects_after("", unterminated);
    CHECK_FALSE(unterminated);
    // Two puffs more, each of two rings of 3 draws.
    wh::math::Lcg twelve_more(short_name);

    for (int draw = 0; draw < 12; ++draw) {
        twelve_more.next();
    }

    CHECK(effects_after("Boggy B. Worm", unterminated) == twelve_more.state());
    CHECK_FALSE(unterminated);
    // A name filling its 17 bytes has no terminating zero: it is reported
    // and taken as 17 letters long.
    CHECK(effects_after("Rambo the Worminator", unterminated) == twelve_more.state());
    CHECK(unterminated);
}

TEST_CASE("a dead worm blows up, says its last line unless its team is passive, and leaves", "[worm death]") {
    for (const std::uint8_t passive : {std::uint8_t{0}, std::uint8_t{1}}) {
        TestMatch match({1});
        match.state.settings.roster[0].passive = passive;
        Worm& worm = match.worm(1, 1);
        match.call(match.worm_id(1, 1), [&](auto&, MatchDelivery& delivery) { die(worm, delivery, -3); });
        CHECK(match.state.objects.at(match.worm_id(1, 1)).removed);
        CHECK(match.record(1, 1).control_state == WormState::DEAD);
        CHECK(gravestones(match) == 1u);
        CHECK(match.state.transient.lines.head == (passive != 0 ? 0u : 1u));
    }
}

// ---- a close-combat weapon's strike (message PUSH) ----

namespace {

void strike_worm(TestMatch& match, const Push& push) {
    Worm& worm = match.worm(1, 1);
    const Payload words = encode(push);
    const Message message{.id = MessageId::PUSH, .payload = words, .size = PAYLOAD_SIZE};
    match.call(match.worm_id(1, 1), [&](auto&, MatchDelivery& delivery) {
        struck(worm, message, delivery, worm.entity.block.x, worm.entity.block.y);
    });
}

// A strike of `damage` with a push up and to the right.
Push blow(PushKind kind = PushKind::PROD, std::int32_t damage = 10, std::int32_t team = 0) {
    return Push{.kind = kind, .dx = 0x20000, .dy = -0x30000, .damage = damage, .team = team};
}

bool noted_part(const MatchState& state, std::string_view part) {
    return std::ranges::find(state.unported.parts, part) != state.unported.parts.end();
}

}  // namespace

TEST_CASE("a strike pushes the worm, throws it into the air and costs it the damage", "[worm death]") {
    TestMatch match({1});
    const Worm& worm = match.worm(1, 1);
    strike_worm(match, blow());
    CHECK(worm.entity.block.speed_x.raw() > 0);
    CHECK(worm.entity.block.speed_y.raw() < 0);
    CHECK(state_of(worm) == WormState::FLYING);
    CHECK(match.record(1, 1).health == 90);
    CHECK(worm.block.recent_hits == 10);
    CHECK(worm.block.struck_this_frame == 1u);
    // At the scheme's fast speed it costs double.
    TestMatch fast({1});
    fast.state.data.frame.movement_speed = 2;
    strike_worm(fast, blow());
    CHECK(fast.record(1, 1).health == 80);
}

TEST_CASE("a strike's kind picks the worm's state and what it refreshes", "[worm death]") {
    struct Case {
        PushKind kind;
        WormState state;
        bool refreshes;
    };

    for (const Case test :
         {Case{PushKind::PROD, WormState::FLYING, true}, Case{PushKind::FIRE, WormState::SLIDING, false},
          Case{PushKind::GUNFIRE, WormState::FLYING, false}, Case{PushKind::KAMIKAZE, WormState::FLYING, true},
          Case{PushKind::DRAGON_BALL, WormState::FLYING, true}, Case{PushKind::BASEBALL_BAT, WormState::FLYING, true},
          Case{PushKind::FIRE_PUNCH, WormState::FLYING, true}, Case{PushKind::ARROW, WormState::TUMBLING, false},
          // A kind no sender uses is taken as any other.
          Case{static_cast<PushKind>(11), WormState::FLYING, false}}) {
        CAPTURE(test.kind);
        TestMatch match({1});
        match.state.settings.fall_damage = 7;
        Worm& worm = match.worm(1, 1);
        worm.block.fall_damage = 0;
        strike_worm(match, blow(test.kind));
        CHECK(state_of(worm) == test.state);
        CHECK((worm.block.fall_damage == 7u) == test.refreshes);
        CHECK((worm.block.run_dust_rate == 0x10000) == (test.kind == PushKind::FIRE));
        CHECK((worm.block.batted == 1u) == (test.kind == PushKind::BASEBALL_BAT));
    }
}

TEST_CASE("a burst's strikes hurt less each time", "[worm death]") {
    for (const PushKind kind : {PushKind::DRILL, PushKind::BLOW_TORCH}) {
        CAPTURE(kind);
        TestMatch match({1});
        Worm& worm = match.worm(1, 1);
        worm.block.burst_strikes = 1;
        strike_worm(match, blow(kind, 10));
        CHECK(worm.block.burst_strikes == 2);
        CHECK(match.record(1, 1).health == 95);
    }

    TestMatch overflow({1});
    overflow.worm(1, 1).block.burst_strikes = -1;
    strike_worm(overflow, blow(PushKind::DRILL, 10));
    CHECK(noted_part(overflow.state, "a burst's strike count past 2^31"));
}

TEST_CASE("the scheme's hit rule refreshes the fall damage, from logic version 144 not for the axe", "[worm death]") {
    struct Case {
        std::int32_t version;
        PushKind kind;
        bool refreshes;
    };

    for (const Case test :
         {Case{143, PushKind::AXE, true}, Case{144, PushKind::AXE, false}, Case{144, PushKind::GUNFIRE, true}}) {
        CAPTURE(test.version, test.kind);
        TestMatch match({1});
        match.state.settings.logic_version = test.version;
        match.state.settings.hit_refreshes_fall_damage = true;
        match.state.settings.fall_damage = 7;
        match.worm(1, 1).block.fall_damage = 0;
        strike_worm(match, blow(test.kind, 0));
        CHECK((match.worm(1, 1).block.fall_damage == 7u) == test.refreshes);
    }
}

TEST_CASE("the axe takes a share of the worm's health, or its last point", "[worm death]") {
    TestMatch match({1});
    match.record(1, 1).health = 80;
    strike_worm(match, blow(PushKind::AXE, 25));
    CHECK(match.record(1, 1).health == 60);
    TestMatch last({1});
    last.record(1, 1).health = 1;
    strike_worm(last, blow(PushKind::AXE, 25));
    CHECK(last.record(1, 1).health == 0);
    // Without damage nothing is taken.
    TestMatch none({1});
    strike_worm(none, blow(PushKind::AXE, 0));
    CHECK(none.record(1, 1).health == 100);
}

TEST_CASE("a strike without damage still throws the worm", "[worm death]") {
    TestMatch match({1});
    strike_worm(match, blow(PushKind::PROD, 0));
    CHECK(state_of(match.worm(1, 1)) == WormState::FLYING);
    CHECK(match.record(1, 1).health == 100);
}

TEST_CASE("a worm halving its impulses is not thrown and takes half the damage and one", "[worm death]") {
    TestMatch match({1});
    Worm& worm = match.worm(1, 1);
    worm.entity.block.halve_impulse = 1;
    const WormState before = state_of(worm);
    strike_worm(match, blow(PushKind::PROD, 10));
    CHECK(state_of(worm) == before);
    CHECK(match.record(1, 1).health == 94);
}

TEST_CASE("one strike a frame; phasing, swimming and some states spare the worm", "[worm death]") {
    TestMatch twice({1});
    strike_worm(twice, blow());
    strike_worm(twice, blow());
    CHECK(twice.record(1, 1).health == 90);

    TestMatch phased({1, 1});
    phased.state.settings.enemy_phasing = Phasing::DAMAGE;
    strike_worm(phased, blow(PushKind::PROD, 10, 2));
    CHECK(phased.record(1, 1).health == 100);
    CHECK(phased.worm(1, 1).entity.block.speed_x.raw() == 0);
    TestMatch allied({1, 1});
    allied.set_alliance(2, 0);
    allied.state.settings.friendly_phasing = Phasing::DAMAGE;
    strike_worm(allied, blow(PushKind::PROD, 10, 2));
    CHECK(allied.record(1, 1).health == 100);
    // An enemy's strike goes through friendly phasing.
    TestMatch enemy({1, 1});
    enemy.state.settings.friendly_phasing = Phasing::DAMAGE;
    strike_worm(enemy, blow(PushKind::PROD, 10, 2));
    CHECK(enemy.record(1, 1).health == 90);

    for (const WormState state : {WormState::FALLEN, WormState::OFF_SIDE, WormState::DROWNING, WormState::KAMIKAZE,
                                  WormState::SUICIDE_BOMBER}) {
        CAPTURE(state);
        TestMatch match({1});
        match.worm(1, 1).entity.block.state = std::to_underlying(state);
        strike_worm(match, blow());
        CHECK(match.record(1, 1).health == 100);
        CHECK(match.worm(1, 1).entity.block.speed_x.raw() == 0);
    }

    for (const std::int32_t version : {498, 499}) {
        CAPTURE(version);
        TestMatch swimming({1});
        swimming.state.settings.logic_version = version;
        Worm& worm = swimming.worm(1, 1);
        worm.entity.block.state = std::to_underlying(WormState::SWIMMING);
        worm.entity.block.speed_x = Fixed::from_int(1);
        strike_worm(swimming, blow());
        CHECK(swimming.record(1, 1).health == 100);
        CHECK(worm.entity.block.speed_y.raw() < 0);
        CHECK(worm.entity.block.speed_x == (version < 499 ? Fixed{} : Fixed::from_int(1)));
    }
}

TEST_CASE("a swimming worm struck knocks like ice in its own slot, at full volume", "[worm death]") {
    TestMatch match({1});
    match.worm(1, 1).entity.block.state = std::to_underlying(WormState::SWIMMING);
    strike_worm(match, blow());
    const std::vector<SoundStarted> started = match.events.told<SoundStarted>();
    REQUIRE(started.size() == 1);
    CHECK(started[0].sound == wh::ids::Sound{wh::ids::EffectSample::FROZEN_WORM_IMPACT});
    CHECK(started[0].volume == Fixed::from_int(1));
    CHECK(started[0].priority == 0);
    CHECK(started[0].slot.owner == match.worm_id(1, 1));
    CHECK(started[0].slot.field == ENTITY_SOUND_FIELD);

    // A worm on land is quiet.
    TestMatch standing({1});
    strike_worm(standing, blow());
    CHECK(standing.events.told<SoundStarted>().empty());
}

TEST_CASE("a struck worm cries out at most every 25 frames, by the match's generator", "[worm death]") {
    TestMatch match({1});
    Worm& worm = match.worm(1, 1);
    match.state.data.frame.frame = 100;
    worm.block.last_ow_frame = 76;
    const std::uint32_t before = match.state.data.random.match_random;
    strike_worm(match, blow(PushKind::PROD, 0));
    CHECK(match.state.data.random.match_random == before);
    worm.block.struck_this_frame = 0;
    worm.block.last_ow_frame = 75;
    strike_worm(match, blow(PushKind::PROD, 0));
    CHECK(match.state.data.random.match_random != before);
    CHECK(worm.block.last_ow_frame == 100u);
}

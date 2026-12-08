// SPDX-License-Identifier: GPL-3.0-or-later
#include <commands/match_view.hh>

#include <support/input_match.hh>

#include <catch2/catch_test_macros.hpp>

#include <cstddef>
#include <utility>
#include <vector>

using namespace wh::controls;
using wh::controls::testing::InputMatch;
using wh::controls::testing::words;
namespace sim = wh::sim;
using Ids = std::vector<sim::MessageId>;

namespace {

constexpr auto SKIP_GO = std::to_underlying(sim::Weapon::SKIP_GO);
constexpr auto SELECT_WORM = std::to_underlying(sim::Weapon::SELECT_WORM);
constexpr auto TELEPORT = std::to_underlying(sim::Weapon::TELEPORT);

// This machine's player away at its team's turn, with a Skip Go in stock.
InputMatch away() {
    InputMatch match;
    match.start_turn();
    match.input.set_away(true);
    match.state.data.teams.inventories[0].counts[static_cast<std::size_t>(SKIP_GO)] = 1;
    return match;
}

sim::AllianceInventory& stock(InputMatch& match) { return match.state.data.teams.inventories[0]; }

}  // namespace

TEST_CASE("an away player's team skips its go") {
    InputMatch match = away();
    const std::vector<sim::Command> commands = match.produce();
    REQUIRE(commands.size() == 2);
    CHECK(commands[0].id == sim::MessageId::SELECT_WEAPON);
    CHECK(words(commands[0]) == std::vector<std::int32_t>{1, 1, SKIP_GO, 1});
    CHECK(commands[1].id == sim::MessageId::FIRE);
}

TEST_CASE("an away player's worm on a rope or flying lets go first, unless the scheme keeps control") {
    InputMatch match = away();

    for (const auto state : {sim::WormState::NINJA_ROPE, sim::WormState::BUNGEE, sim::WormState::PARACHUTE}) {
        match.set_state(state);
        CHECK(match.produce_ids() == Ids{sim::MessageId::JUMP});
    }

    match.set_state(sim::WormState::JET_PACK);
    CHECK(match.produce_ids() == Ids{sim::MessageId::JUMP});
    match.state.setup.control_rules = 1;
    CHECK(match.produce_ids() == Ids{sim::MessageId::SELECT_WEAPON, sim::MessageId::FIRE});
}

TEST_CASE("an away player's worm skips from any state that can act") {
    InputMatch match = away();

    for (const auto state : {sim::WormState::WALKING, sim::WormState::AIMING, sim::WormState::IDLE_BLOCKED}) {
        match.set_state(state);
        CHECK(match.produce_ids() == Ids{sim::MessageId::SELECT_WEAPON, sim::MessageId::FIRE});
    }

    match.set_state(sim::WormState::KNOCKED);
    CHECK(match.produce().empty());
}

TEST_CASE("an away player's worm waiting to be placed is not ported") {
    InputMatch match = away();
    match.set_state(sim::WormState::AWAITING_SPAWN);
    CHECK(match.produce().empty());
    CHECK(match.input.unported().size() == 1);
}

TEST_CASE("an away player waits without a Skip Go to use") {
    InputMatch match = away();
    SECTION("none in stock") { stock(match).counts[static_cast<std::size_t>(SKIP_GO)] = 0; }
    SECTION("held back") { stock(match).flags[static_cast<std::size_t>(SKIP_GO)] = 1; }
    SECTION("held back while a worm waits, from rules 484") {
        stock(match).flags[static_cast<std::size_t>(SKIP_GO)] = 1;
        match.state.data.teams.worm_awaiting_spawn = 1;
        match.state.setup.weapon_rules_version = 484;
    }

    CHECK(match.produce().empty());
}

TEST_CASE("before rules 484 a held-back Skip Go is used while a worm waits") {
    InputMatch match = away();
    stock(match).flags[static_cast<std::size_t>(SKIP_GO)] = 1;
    match.state.data.teams.worm_awaiting_spawn = 1;
    CHECK(match.produce().size() == 2);
}

TEST_CASE("an away player's team waits while it may not choose") {
    InputMatch match = away();
    SECTION("here") { match.input.set_away(false); }
    SECTION("the choice closed") { match.team(1).block.weapon_choice_open = 0; }
    SECTION("ammo owed") { match.team(1).block.ammo_owed = 1; }
    SECTION("the turn running") { match.record().turn_running = 1; }
    SECTION("a detonator out") { match.team(1).block.detonators_out = 1; }
    SECTION("a worm outside the records") { match.team(1).block.worm = 9; }
    CHECK(match.produce().empty());
}

TEST_CASE("a refused placement chooses its weapon again where the cursor was") {
    InputMatch match;
    match.start_turn();
    match.state.data.teams.inventories[0].counts[static_cast<std::size_t>(TELEPORT)] = 1;
    match.input.team(1).reselect_weapon = sim::Weapon::TELEPORT;
    match.input.team(1).reselect_x = 12;
    match.input.team(1).reselect_y = 34;
    const std::vector<sim::Command> commands = match.produce();
    REQUIRE(commands.size() == 2);
    CHECK(words(commands[0]) == std::vector<std::int32_t>{1, 1, TELEPORT, 1});
    CHECK(words(commands[1]) == std::vector<std::int32_t>{1, 12, 34});
    CHECK(match.input.team(1).reselect_weapon == sim::Weapon::NONE);
}

TEST_CASE("the stock a team can use now") {
    InputMatch match(6);
    stock(match).counts[static_cast<std::size_t>(TELEPORT)] = 2;
    stock(match).flags[static_cast<std::size_t>(TELEPORT)] = 1;
    CHECK(available_ammo(match.state, 1, sim::Weapon::TELEPORT) == 0);
    // While a worm waits to be placed only the delays of rules 484 hold back,
    // and never the Teleport's.
    match.state.data.teams.worm_awaiting_spawn = 1;
    CHECK(available_ammo(match.state, 1, sim::Weapon::TELEPORT) == 2);
    match.state.setup.weapon_rules_version = 484;
    CHECK(available_ammo(match.state, 1, sim::Weapon::TELEPORT) == 2);
    const auto bazooka = std::to_underlying(sim::Weapon::BAZOOKA);
    stock(match).counts[static_cast<std::size_t>(bazooka)] = 1;
    stock(match).flags[static_cast<std::size_t>(bazooka)] = 1;
    CHECK(available_ammo(match.state, 1, sim::Weapon::BAZOOKA) == 0);
    // The sixth team's alliance is after the records.
    match.state.data.teams.last_team_alliance_group = 1;
    match.state.data.teams.inventories[1].counts[static_cast<std::size_t>(bazooka)] = 3;
    CHECK(alliance_of(match.state, 6) == 1);
    CHECK(available_ammo(match.state, 6, sim::Weapon::BAZOOKA) == 3);
}

TEST_CASE("the Select Worm needs a second living worm from rules -2") {
    InputMatch match;
    stock(match).counts[static_cast<std::size_t>(SELECT_WORM)] = 1;
    CHECK(available_ammo(match.state, 1, sim::Weapon::SELECT_WORM) == 0);
    sim::TeamRecord& record = match.state.data.teams.teams[0];
    record.worm_count = 2;
    record.worms[1].health = 1;
    CHECK(available_ammo(match.state, 1, sim::Weapon::SELECT_WORM) == 1);
    record.worms[1].health = 0;
    record.worm_count = 20;
    CHECK(available_ammo(match.state, 1, sim::Weapon::SELECT_WORM) == 0);
    match.state.setup.weapon_rules_version = -3;
    CHECK(available_ammo(match.state, 1, sim::Weapon::SELECT_WORM) == 1);
}

TEST_CASE("a team's records and worms, found the way WA.exe finds them") {
    InputMatch match(2);
    CHECK(worm_record(match.state, 0, 1) == nullptr);
    CHECK(worm_record(match.state, 7, 1) == nullptr);
    CHECK(worm_record(match.state, 1, 0) == nullptr);
    CHECK(worm_record(match.state, 1, 9) == nullptr);
    CHECK(worm_record(match.state, 2, 8) == &match.state.data.teams.teams[1].worms[7]);
    CHECK(find_worm(match.state, 2, 1) == &match.worm(2));
    // The newest of two registered alike, and never a removed one.
    sim::Worm twin = match.worm(2);
    const sim::ObjectId twin_id = match.state.objects.add(match.team_id(2), twin);
    CHECK(find_worm(match.state, 2, 1) == &match.state.objects.get<sim::Worm>(twin_id));
    match.state.objects.remove(twin_id);
    CHECK(find_worm(match.state, 2, 1) == &match.worm(2));
    CHECK(find_worm(match.state, 2, 2) == nullptr);
}

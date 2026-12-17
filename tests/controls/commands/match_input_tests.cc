// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/controls/profile/default_bindings.hh>
#include <wh/controls/profile/wa_bindings.hh>
#include <wh/sim/messages/flash.hh>
#include <wh/sim/state/realtime.hh>

#include <support/input_match.hh>

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <span>
#include <vector>

using namespace wh::controls;
using wh::controls::testing::InputMatch;
namespace sim = wh::sim;
using Ids = std::vector<sim::MessageId>;

TEST_CASE("the turn's start gives this machine's team the keyboard and the turn") {
    InputMatch match;
    CHECK(match.input.focus().keyboard.size() == 1);  // the manager's
    match.start_turn();
    match.key(Key::RETURN, true);
    CHECK(match.produce_ids() == Ids{sim::MessageId::JUMP});
    CHECK(match.input.team(1).keyboard.held());
    CHECK(match.input.team(1).turn.held());
    CHECK(match.input.focus().keyboard.on_top(match.input.team(1).keyboard));
    CHECK(match.input.unported().empty());
}

TEST_CASE("with every team in a realtime turn this machine's team alone takes the keyboard and makes keys",
          "[realtime]") {
    InputMatch match(2);
    sim::enable_realtime(match.state, sim::RealtimeRule{.mode = sim::RealtimeMode::RACE, .finish = {}});
    match.team(1).block.has_turn = 1;
    match.team(2).block.has_turn = 1;
    match.input.on_event(sim::TurnStarts{.team = 1});
    match.input.on_event(sim::TurnStarts{.team = 2});
    match.key(Key::LEFT, true);
    const std::vector<sim::Command> commands = match.produce();
    REQUIRE(commands.size() == 1);
    CHECK(commands[0].id == sim::MessageId::WALK_LEFT);
    CHECK(testing::words(commands[0]) == std::vector<std::int32_t>{1});
    CHECK(match.input.team(1).keyboard.held());
    CHECK(match.input.team(1).turn.held());
    CHECK_FALSE(match.input.team(2).keyboard.held());
    CHECK_FALSE(match.input.team(2).turn.held());
}

TEST_CASE("another machine's team takes no places") {
    InputMatch match(2);
    match.team(1).block.has_turn = 0;
    match.team(2).block.has_turn = 1;
    match.start_turn(2);
    match.key(Key::RETURN, true);
    CHECK(match.produce().empty());
    CHECK_FALSE(match.input.team(2).keyboard.held());
    // Its worm freed takes none either.
    match.input.on_event(sim::WormFree{.team = 2});
    CHECK(match.produce().empty());
    CHECK_FALSE(match.input.team(2).turn.held());
}

TEST_CASE("what the match tells of teams not in it, or numbered past six, changes nothing") {
    InputMatch match;
    match.state.objects.remove(match.worm_id());
    match.input.on_event(sim::TurnStarts{.team = 4});
    match.input.on_event(sim::Flash{});
    sim::Team stray{};
    stray.block.team = 7;
    stray.block.has_turn = 1;
    static_cast<void>(match.state.objects.add(match.state.objects.root(), stray));
    sim::Team zero{};
    zero.block.has_turn = 1;
    static_cast<void>(match.state.objects.add(match.state.objects.root(), zero));
    match.input.on_event(sim::TurnStarts{.team = 7});
    match.input.on_event(sim::TurnStarts{.team = 0});
    match.key(Key::RETURN, true);
    CHECK(match.produce().empty());
    CHECK(match.input.focus().keyboard.size() == 1);
}

TEST_CASE("a worm freed takes back the places the team gave up") {
    InputMatch match;
    match.start_turn();
    match.input.on_event(sim::TurnEnds{.team = 1});
    CHECK(match.produce().empty());
    CHECK_FALSE(match.input.team(1).keyboard.held());
    CHECK_FALSE(match.input.team(1).turn.held());
    match.input.team(1).place_when_ready = true;
    match.input.on_event(sim::WormFree{.team = 1});
    static_cast<void>(match.produce());
    CHECK(match.input.team(1).keyboard.held());
    CHECK(match.input.team(1).turn.held());
    // The latches were reset with the keyboard's place.
    CHECK_FALSE(match.input.team(1).place_when_ready);
    // Held places stay, and the latches with them.
    match.input.team(1).place_when_ready = true;
    const FocusHandle keyboard = match.input.team(1).keyboard;
    match.input.on_event(sim::WormFree{.team = 1});
    static_cast<void>(match.produce());
    CHECK(match.input.team(1).keyboard == keyboard);
    CHECK(match.input.team(1).place_when_ready);
}

TEST_CASE("a turn starting while another part has the keyboard takes a held Space") {
    InputMatch match;
    match.team(1).block.weapon = sim::Weapon::BAZOOKA;
    FocusHandle engine = match.input.focus().keyboard.acquire(3);
    match.key(Key::SPACE, true);
    match.start_turn();
    CHECK(match.produce().empty());
    match.input.focus().keyboard.release(engine);
    // The press was taken: holding Space on fires nothing.
    CHECK(match.produce().empty());
    match.key(Key::SPACE, false);
    match.key(Key::SPACE, true);
    CHECK(match.produce_ids() == Ids{sim::MessageId::FIRE});
}

TEST_CASE("the cursor is taken up over the worm, or kept while the worm waits to be placed") {
    InputMatch match;
    match.start_turn();
    match.take_cursor(1, 0x10000 * 300, 0x10000 * 200);
    static_cast<void>(match.produce());
    CHECK(match.input.cursor().x == 0x10000 * 300);
    CHECK(match.input.cursor().y == 0x10000 * 200);
    CHECK(match.input.team(1).aims_with_cursor);
    CHECK(match.input.team(1).pointer.held());
    // Taken again, the pointer's place stays.
    const FocusHandle pointer = match.input.team(1).pointer;
    match.input.on_event(sim::CursorTaken{.team = 1, .x = 5, .y = 0x10000 * 100, .awaiting_spawn = true});
    static_cast<void>(match.produce());
    CHECK(match.input.team(1).pointer == pointer);
    CHECK(match.input.cursor().x == 0x10000 * 300);
    CHECK(match.input.cursor().y == 0x10000 * 100);
    match.input.on_event(sim::CursorTaken{.team = 1, .x = 5, .y = 0x10000 * 150, .awaiting_spawn = true});
    static_cast<void>(match.produce());
    CHECK(match.input.cursor().y == 0x10000 * 100);
    // Put down.
    match.input.on_event(sim::CursorReleased{.team = 1});
    static_cast<void>(match.produce());
    CHECK_FALSE(match.input.team(1).aims_with_cursor);
    CHECK_FALSE(match.input.team(1).pointer.held());
}

TEST_CASE("another machine's team moves the cursor but takes no pointer") {
    InputMatch match(2);
    match.take_cursor(2, 7, 9);
    static_cast<void>(match.produce());
    CHECK(match.input.cursor().x == 7);
    CHECK_FALSE(match.input.team(2).aims_with_cursor);
    CHECK_FALSE(match.input.team(2).pointer.held());
}

TEST_CASE("a girder's cursor is taken where the match says; its choice keeps it in view") {
    InputMatch match;
    match.team(1).block.weapon = sim::Weapon::GIRDER;
    match.take_cursor(1, 7, 9);
    static_cast<void>(match.produce());
    CHECK(match.input.cursor().x == 7);
    CHECK(match.input.cursor().y == 9);
    CHECK(match.input.unported().empty());
}

TEST_CASE("the cursor is put where the match says, and a Teleport waits for the worm") {
    InputMatch match;
    match.input.on_event(sim::CursorPlaced{.team = 1, .x = 3, .y = 4});
    static_cast<void>(match.produce());
    CHECK(match.input.cursor().x == 3);
    CHECK(match.input.cursor().y == 4);
    CHECK_FALSE(match.input.team(1).place_when_ready);
    match.input.on_event(sim::CursorPlaced{.team = 1, .x = 5, .y = 6, .place_when_ready = true});
    static_cast<void>(match.produce());
    CHECK(match.input.team(1).place_when_ready);
}

TEST_CASE("only this machine's team with its turn, in a match it draws and does not replay, makes commands") {
    InputMatch match;
    match.start_turn();
    match.key(Key::RETURN, true);
    SECTION("no display") { match.state.setup.has_display = false; }
    SECTION("another player's") { match.state.settings.local_player = 1; }
    SECTION("a replay") { match.state.transient.sync.replaying = 1; }
    SECTION("not its turn") { match.team(1).block.has_turn = 0; }
    CHECK(match.produce().empty());
}

TEST_CASE("objects that are not teams, and removed teams, are passed over") {
    InputMatch match(2);
    match.start_turn();
    match.key(Key::RETURN, true);
    sim::Team stray{};
    stray.block.team = 7;
    static_cast<void>(match.state.objects.add(match.state.objects.root(), stray));
    sim::Team zero{};
    static_cast<void>(match.state.objects.add(match.state.objects.root(), zero));
    CHECK(match.produce_ids() == Ids{sim::MessageId::JUMP});
    match.key(Key::RETURN, false);
    match.key(Key::RETURN, true);
    match.state.objects.remove(match.team_id(1));
    CHECK(match.produce().empty());
}

TEST_CASE("a worm done reads only the panel") {
    InputMatch match;
    match.start_turn();
    match.team(1).block.worm_done = 1;
    match.key(Key::RETURN, true);
    CHECK(match.produce().empty());
}

TEST_CASE("while the team's shot walks, the worm's keys hold their movement from logic version 487") {
    InputMatch match;
    match.start_turn();
    match.team(1).block.walking_shots = 1;
    match.state.data.frame.worm_select = 1;
    match.key(Key::TAB, true);
    match.key(Key::LEFT, true);
    match.key(Key::T, true);
    CHECK(match.produce_ids() == Ids{sim::MessageId::ARM_POSITION_LOCK, sim::MessageId::NEXT_WORM});
    match.state.settings.logic_version = 486;
    match.key(Key::TAB, false);
    match.key(Key::TAB, true);
    CHECK(match.produce().empty());
}

TEST_CASE("a busy team detonates and steers its shot") {
    InputMatch match;
    match.start_turn();
    sim::Team& team = match.team(1);
    team.block.busy = 1;
    team.block.detonators_out = 1;
    match.key(Key::SPACE, true);
    CHECK(match.produce_ids() == Ids{sim::MessageId::DETONATE});
    // Held, it detonates once.
    CHECK(match.produce().empty());
    // A detonation asked for without the key: a cluster shot set off early
    // (message DETONATE_OWED, DetonateQueued).
    match.input.on_event(sim::DetonateQueued{.team = 1});
    CHECK(match.produce_ids() == Ids{sim::MessageId::DETONATE});
    CHECK_FALSE(match.input.team(1).detonate_requested);
    // The fire latch lets go once its key is no longer taken.
    match.input.team(1).fire_held = true;
    match.input.team(1).fire_action = Action::FIRE;
    CHECK(match.produce().empty());
    CHECK(match.input.team(1).fire_held);
    match.key(Key::SPACE, false);
    CHECK(match.produce().empty());
    CHECK_FALSE(match.input.team(1).fire_held);
    // Steering.
    team.block.detonators_out = 0;
    team.block.walking_shots = 1;
    CHECK(match.produce().empty());
    match.key(Key::LEFT, true);
    match.key(Key::RIGHT, true);
    CHECK(match.produce_ids() == Ids{sim::MessageId::STEER_LEFT, sim::MessageId::STEER_RIGHT});
}

TEST_CASE("Return detonates where the keys swap") {
    InputMatch match;
    match.start_turn();
    match.team(1).block.busy = 1;
    match.team(1).block.detonators_out = 1;
    match.team(1).block.worm_done = 1;
    SECTION("the jet pack") { match.set_state(sim::WormState::JET_PACK); }
    SECTION("the rope") { match.set_state(sim::WormState::NINJA_ROPE); }
    SECTION("a rope used") { match.worm().block.rope_used = 1; }
    SECTION("a rope used, falling") {
        match.set_state(sim::WormState::FALLING);
        match.worm().block.rope_used = 1;
    }

    match.key(Key::SPACE, true);
    CHECK(match.produce().empty());
    match.key(Key::RETURN, true);
    CHECK(match.produce_ids() == Ids{sim::MessageId::DETONATE});
}

TEST_CASE("a busy team's keys wait for the keyboard's place on top") {
    InputMatch match;
    match.team(1).block.busy = 1;
    match.team(1).block.detonators_out = 1;
    match.team(1).block.worm_done = 1;
    match.key(Key::SPACE, true);
    CHECK(match.produce().empty());
    match.start_turn();
    FocusHandle engine = match.input.focus().keyboard.acquire(3);
    CHECK(match.produce().empty());
    match.input.focus().keyboard.release(engine);
    match.key(Key::SPACE, false);
    match.key(Key::SPACE, true);
    CHECK(match.produce_ids() == Ids{sim::MessageId::DETONATE});
}

TEST_CASE("a busy team without its worm") {
    InputMatch match;
    match.start_turn();
    match.team(1).block.busy = 1;
    match.team(1).block.worm = 2;
    match.team(1).block.worm_done = 1;
    SECTION("reads through a null worm in WA.exe") {
        CHECK(match.produce().empty());
        CHECK(match.input.unported().size() == 1);
    }

    SECTION("returns under the old timeout rules") {
        match.state.settings.retreat_on_timeout = true;
        match.state.settings.logic_version = 486;
        CHECK(match.produce().empty());
        CHECK(match.input.unported().empty());
    }

    SECTION("reads through it under the timeout rules from 487") {
        match.state.settings.retreat_on_timeout = true;
        CHECK(match.produce().empty());
        CHECK(match.input.unported().size() == 1);
    }
}

TEST_CASE("the active worm's keys need the keyboard's place on top and a worm that can act") {
    InputMatch match;
    match.key(Key::RETURN, true);
    SECTION("no place") {}
    SECTION("a place below another") {
        match.start_turn();
        static_cast<void>(match.input.focus().keyboard.acquire(3));
    }

    SECTION("a worm waiting to be placed") {
        match.start_turn();
        match.set_state(sim::WormState::AWAITING_SPAWN);
    }

    SECTION("a worm outside the records") {
        match.start_turn();
        match.team(1).block.worm = 9;
    }

    CHECK(match.produce().empty());
}

TEST_CASE("a turn starting with the keyboard's stack full takes no place, and resets the latches") {
    InputMatch match;

    for (int place = 1; place < 16; ++place) {
        static_cast<void>(match.input.focus().keyboard.acquire(3));
    }

    match.input.team(1).place_when_ready = true;
    match.start_turn();
    CHECK_FALSE(match.input.team(1).keyboard.held());
    CHECK_FALSE(match.input.team(1).place_when_ready);
}

TEST_CASE("a worm outside the records reads no worm keys while its shot walks") {
    InputMatch match;
    match.start_turn();
    match.team(1).block.walking_shots = 1;
    match.team(1).block.worm = 9;
    match.key(Key::T, true);
    CHECK(match.produce().empty());
}

TEST_CASE("the input's parts are reachable") {
    InputMatch match;
    CHECK(match.input.reader().model() == EdgeModel::WA);
    CHECK(match.input.pointer().read(match.devices).buttons == PointerButtons{});
}

TEST_CASE("new bindings reach the pointer's buttons") {
    InputMatch match;
    const auto stands_in = [&match](PointerButton button, Control control) {
        const std::span<const Control> controls = match.input.pointer().controls(button);
        return std::ranges::find(controls, control) != controls.end();
    };
    REQUIRE_FALSE(stands_in(PointerButton::SECONDARY, GamepadButton::NORTH));
    match.input.set_bindings(default_bindings());
    CHECK(stands_in(PointerButton::SECONDARY, GamepadButton::NORTH));
    CHECK(stands_in(PointerButton::SECONDARY, MouseButton::RIGHT));
    match.input.set_bindings(wa_bindings());
    CHECK_FALSE(stands_in(PointerButton::SECONDARY, GamepadButton::NORTH));
}

TEST_CASE("a player named plays instead of the match's") {
    InputMatch match(2);
    match.team(1).block.has_turn = 0;
    match.team(2).block.has_turn = 1;
    CHECK(match.input.player(match.state) == 0);
    match.input.set_player(1);
    CHECK(match.input.player(match.state) == 1);
    match.start_turn(2);
    match.key(Key::RETURN, true);
    CHECK(match.produce_ids() == Ids{sim::MessageId::JUMP});
    match.input.set_player(std::nullopt);
    match.key(Key::RETURN, false);
    match.key(Key::RETURN, true);
    CHECK(match.produce().empty());
}

TEST_CASE("the cursor starts in the map's middle, sent from there") {
    InputMatch match;
    match.state.setup.map_width = 1921;
    match.state.setup.map_height = 697;
    match.input.settle(match.state, match.devices);
    CHECK(match.input.cursor() ==
          Cursor{.x = 1921 * 0x8000, .y = 697 * 0x8000, .sent_x = 1921 * 0x8000, .sent_y = 697 * 0x8000});
    // Only once.
    match.input.cursor().x = 5;
    match.input.settle(match.state, match.devices);
    CHECK(match.input.cursor().x == 5);
}

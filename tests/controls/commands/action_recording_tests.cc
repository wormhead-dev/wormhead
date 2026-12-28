// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/controls/commands/recorded_input.hh>
#include <wh/controls/profile/default_bindings.hh>

#include <support/input_match.hh>

#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <optional>
#include <vector>

using namespace wh::controls;
using wh::controls::testing::InputMatch;
using wh::controls::testing::words;
namespace sim = wh::sim;
namespace math = wh::math;

namespace {

constexpr std::int32_t PIXEL = 0x10000;

InputMatch aiming_match() {
    InputMatch match;
    match.input = MatchInput(ActionReader(EdgeModel::WA, default_bindings()));
    match.input.set_mouse_bound(true);
    match.input.set_own_panel(true);
    match.input.set_only_team(1);
    match.state.setup.map_left = math::Fixed::from_int(0);
    match.state.setup.map_right = math::Fixed::from_int(1000);
    match.state.data.frame.water_level = 900;
    match.state.setup.has_border = true;
    match.input.on_event(sim::TurnStarts{.team = 1});
    match.input.on_event(sim::CursorReleased{.team = 1});
    match.start_turn(1);
    match.team(1).block.weapon = sim::Weapon::AIR_STRIKE;
    match.team(1).transient.weapon_traits.aims_at_point = 1;
    match.team(1).transient.weapon_traits.uses_cursor = 1;
    match.take_cursor(1, 100 * PIXEL, 50 * PIXEL);
    // The cursor's first place is sent once.
    const std::vector<sim::Command> first = match.produce();
    REQUIRE(first.size() == 1);
    return match;
}

void same_events(MatchInput& input, bool aiming = false) {
    input.on_event(sim::TurnStarts{.team = 1});
    input.on_event(sim::CursorReleased{.team = 1});
    if (aiming) {
        input.on_event(sim::CursorTaken{.team = 1, .x = 100 * PIXEL, .y = 50 * PIXEL});
    }
}

}  // namespace

TEST_CASE("ActionBits keeps one bit per action, with out-of-range actions ignored") {
    ActionBits bits;
    CHECK_FALSE(bits.test(Action::FIRE));
    bits.set(Action::FIRE);
    CHECK(bits.test(Action::FIRE));
    bits.set(Action::FIRE, false);
    CHECK_FALSE(bits.test(Action::FIRE));
    bits.set(static_cast<Action>(255));
    CHECK_FALSE(bits.test(static_cast<Action>(255)));
    CHECK(bits == ActionBits{});
    bits.words().at(0) = 1;
    CHECK(bits.test(Action::NEXT_WORM));
    const ActionBits& const_bits = bits;
    CHECK(const_bits.words().at(0) == 1);
    ActionLog log;
    CHECK(log.empty());
    log.frames.push_back(ActionFrame{});
    CHECK(log.size() == 1);
}

TEST_CASE("ActionCapture records held actions, pointer motion and repeated strokes") {
    InputMatch match;
    match.input = MatchInput(ActionReader(EdgeModel::WA, default_bindings()));
    match.input.set_mouse_bound(true);
    match.input.set_own_panel(true);
    match.input.set_only_team(1);
    match.start_turn(1);
    ActionCapture capture(match.input);
    const EngineFrame engine{.elapsed = 123};

    match.key(Key::LEFT, true);
    match.move(4, -3);
    const ActionFrame first = capture.sample(match.devices, engine);
    CHECK(first.engine.elapsed == 123);
    CHECK(first.motion == PointerMotion{.dx = 4, .dy = -3});
    CHECK(first.held.test(Action::WALK_LEFT));
    CHECK_FALSE(first.repeated.test(Action::WALK_LEFT));

    // A second key-down while held is the platform's auto-repeat.
    match.key(Key::LEFT, true);
    const ActionFrame again = capture.sample(match.devices, engine);
    CHECK(again.held.test(Action::WALK_LEFT));
    CHECK(again.repeated.test(Action::WALK_LEFT));

    // The mouse's button is the pointer's primary action, and the lock key's
    // light its held action.
    match.button(MouseButton::LEFT, true);
    static_cast<void>(match.devices.apply(LockEvent{.key = Key::SCROLL_LOCK, .on = true}));
    const ActionFrame buttons = capture.sample(match.devices, engine);
    CHECK(buttons.held.test(Action::POINTER_PRIMARY));
    CHECK(buttons.held.test(Action::CAMERA_SCROLL_LOCK));
    // The pointer's held button is sampled again without being repeated.
    const ActionFrame pointed = capture.sample(match.devices, engine);
    CHECK(pointed.held.test(Action::POINTER_PRIMARY));
    CHECK_FALSE(pointed.repeated.test(Action::POINTER_PRIMARY));
    CHECK_FALSE(match.input.reader().physical_held(match.devices, static_cast<Action>(255)));
    match.button(MouseButton::LEFT, false);
    match.key(Key::LEFT, false);
    const ActionFrame released = capture.sample(match.devices, engine);
    CHECK_FALSE(released.held.test(Action::WALK_LEFT));
    CHECK_FALSE(released.held.test(Action::POINTER_PRIMARY));
}

TEST_CASE("RecordedInput plays held actions into the same commands against the same state") {
    InputMatch match;
    match.input = MatchInput(ActionReader(EdgeModel::WA, default_bindings()));
    match.input.set_mouse_bound(true);
    match.input.set_own_panel(true);
    match.input.set_only_team(1);
    match.start_turn(1);

    ActionCapture capture(match.input);
    constexpr EngineFrame ENGINE{.elapsed = 0};
    match.key(Key::LEFT, true);
    match.move(2, 0);
    const ActionFrame frame = capture.sample(match.devices, ENGINE);
    match.input.frame(match.state, match.devices, ENGINE);
    const std::vector<sim::Command> live = match.produce();
    REQUIRE_FALSE(live.empty());

    ActionLog log{.frames = {frame}};
    RecordedInput recorded(log, 1, 0, true, true);
    same_events(recorded.input());
    recorded.frame(match.state);
    recorded.frame(match.state);  // the same frame is applied once
    CHECK(recorded.keys(match.state).cursor.has_value());
    const std::vector<sim::Command> replayed = recorded.produce(match.state);
    CHECK(replayed.size() == live.size());
    for (std::size_t index = 0; index < std::min(live.size(), replayed.size()); ++index) {
        CHECK(replayed[index].id == live[index].id);
        CHECK(words(replayed[index]) == words(live[index]));
    }
    CHECK(recorded.done());
    CHECK(recorded.take_probes().empty());
    // Once the log is exhausted the controls are released and make nothing.
    match.key(Key::LEFT, false);
    static_cast<void>(recorded.produce(match.state));
}

TEST_CASE("RecordedInput's held fire makes a command in another state") {
    InputMatch match;
    match.input = MatchInput(ActionReader(EdgeModel::WA, default_bindings()));
    match.input.set_mouse_bound(true);
    match.input.set_own_panel(true);
    match.input.set_only_team(1);
    match.start_turn(1);
    ActionCapture capture(match.input);
    constexpr EngineFrame ENGINE{};

    match.key(Key::SPACE, true);
    const ActionFrame frame = capture.sample(match.devices, ENGINE);
    match.input.frame(match.state, match.devices, ENGINE);
    CHECK(match.produce().empty());

    ActionLog log{.frames = {frame}};
    RecordedInput recorded(log, 1, 0, true, true);
    same_events(recorded.input());
    CHECK(recorded.produce(match.state).empty());

    sim::MatchState armed = match.state;
    for (auto& node : armed.objects) {
        if (auto* team = std::get_if<sim::Team>(&node.kind); team != nullptr && team->block.team == 1) {
            team->block.weapon = sim::Weapon::GRENADE;
        }
    }

    RecordedInput again(log, 1, 0, true, true);
    same_events(again.input());
    const std::vector<sim::Command> commands = again.produce(armed);
    REQUIRE(commands.size() == 1);
    CHECK(commands.front().id == sim::MessageId::FIRE);
}

TEST_CASE("RecordedInput replays the pointer's cursor motion and click") {
    InputMatch match = aiming_match();
    ActionCapture capture(match.input);
    constexpr EngineFrame ENGINE{};

    match.move(3, -4);
    const ActionFrame move_frame = capture.sample(match.devices, ENGINE);
    match.input.frame(match.state, match.devices, ENGINE);
    const std::vector<sim::Command> live_move = match.produce();
    REQUIRE(live_move.size() == 1);
    CHECK(live_move.front().id == sim::MessageId::AIM_POSITION);
    CHECK(words(live_move.front()) == std::vector<std::int32_t>{1, 103, 46});

    match.set_state(sim::WormState::AIMING);
    match.team(1).unhashed.cursor_way = -1;
    match.team(1).unhashed.target_handle = 3;
    match.button(MouseButton::LEFT, true);
    const ActionFrame click_frame = capture.sample(match.devices, ENGINE);
    match.input.frame(match.state, match.devices, ENGINE);
    const std::vector<sim::Command> live_click = match.produce();
    REQUIRE(live_click.size() == 2);

    sim::MatchState replay_state = match.state;
    RecordedInput recorded(ActionLog{.frames = {move_frame, click_frame}}, 1, 0, true, true);
    same_events(recorded.input(), true);
    static_cast<void>(recorded.produce(replay_state));
    const std::vector<sim::Command> replayed = recorded.produce(replay_state);
    REQUIRE(replayed.size() == 2);
    CHECK(replayed.front().id == sim::MessageId::SET_TARGET);
    CHECK(replayed.back().id == sim::MessageId::FIRE);
}

TEST_CASE("MatchInput::set_only_team keeps every other team out of produce") {
    InputMatch match(2);
    match.team(2).block.player = match.state.settings.local_player;
    match.team(2).block.has_turn = 1;
    match.input.on_event(sim::TurnStarts{.team = 1});
    match.input.set_only_team(1);
    match.key(Key::LEFT, true);
    const std::vector<sim::Command> commands = match.input.produce(match.state, match.devices);
    REQUIRE_FALSE(commands.empty());
    CHECK(std::ranges::all_of(commands, [](const sim::Command& command) {
        return command.id == sim::MessageId::WALK_LEFT && !command.payload.empty() && command.payload[0] == 1;
    }));
    match.input.set_only_team(2);
    CHECK(match.input.produce(match.state, match.devices).empty());
    CHECK(match.input.local_input(match.state, match.devices).cursor.has_value());
    match.input.frame(match.state, match.devices, {});
    match.input.set_only_team(1);
    CHECK(match.input.local_input(match.state, match.devices).cursor.has_value());
    match.input.frame(match.state, match.devices, {});
}

TEST_CASE("RecordedInput replays a repeated stroke and can leave the player at the match's own") {
    InputMatch match;
    match.input = MatchInput(ActionReader(EdgeModel::WA, default_bindings()));
    match.input.set_mouse_bound(true);
    match.input.set_own_panel(true);
    match.input.set_only_team(1);
    match.start_turn(1);
    ActionCapture capture(match.input);
    constexpr EngineFrame ENGINE{};
    match.key(Key::LEFT, true);
    const ActionFrame first = capture.sample(match.devices, ENGINE);
    match.key(Key::LEFT, true);
    const ActionFrame repeat = capture.sample(match.devices, ENGINE);
    match.input.frame(match.state, match.devices, ENGINE);
    const std::vector<sim::Command> live = match.produce();
    REQUIRE_FALSE(live.empty());

    RecordedInput recorded(ActionLog{.frames = {first, repeat}}, 1);
    same_events(recorded.input());
    const std::vector<sim::Command> first_commands = recorded.produce(match.state);
    REQUIRE_FALSE(first_commands.empty());
    const std::vector<sim::Command> repeated = recorded.produce(match.state);
    CHECK(repeated == live);
    CHECK(recorded.done());
}

TEST_CASE("physical held actions read the per-action edge model and a held frame does not repeat") {
    BindingSet bindings;
    bindings.bind(Action::FIRE, {{.control = Key::A}});
    Devices devices;
    static_cast<void>(devices.apply(KeyEvent{.key = Key::A, .down = true}));
    const ActionReader reader(EdgeModel::PER_ACTION, bindings);
    CHECK(reader.physical_held(devices, Action::FIRE));

    ActionFrame held;
    held.held.set(Action::FIRE);
    InputMatch match;
    match.input.set_only_team(1);
    RecordedInput recorded(ActionLog{.frames = {held, held}}, 1);
    same_events(recorded.input());
    static_cast<void>(recorded.produce(match.state));
    static_cast<void>(recorded.produce(match.state));
    CHECK(recorded.done());
}

TEST_CASE("RecordedInput keys read the current frame before or after produce") {
    InputMatch match;
    match.input = MatchInput(ActionReader(EdgeModel::WA, default_bindings()));
    match.input.set_mouse_bound(true);
    match.input.set_own_panel(true);
    match.input.set_only_team(1);
    match.start_turn(1);
    ActionCapture capture(match.input);
    constexpr EngineFrame ENGINE{};
    match.key(Key::LEFT, true);
    const ActionFrame held = capture.sample(match.devices, ENGINE);
    match.key(Key::LEFT, false);
    const ActionFrame released = capture.sample(match.devices, ENGINE);

    ActionLog log{.frames = {held, released}};
    RecordedInput recorded(log, 1, 0, true, true);
    const RecordedInput& const_recorded = recorded;
    CHECK(const_recorded.log() == log);
    CHECK_FALSE(const_recorded.input().chat().open);
    recorded.input().on_event(sim::TurnStarts{.team = 1});
    recorded.input().on_event(sim::CursorTaken{.team = 1, .x = 40 * PIXEL, .y = 50 * PIXEL});
    // keys before produce settles the current frame's reaction and sees its
    // cursor.
    const sim::LocalInput before = recorded.keys(match.state);
    REQUIRE(before.cursor.has_value());
    CHECK(before.cursor.value().x.raw() == 40 * PIXEL);
    CHECK(recorded.frame_index() == 0);
    CHECK_FALSE(recorded.produce(match.state).empty());
    CHECK(recorded.frame_index() == 1);
    // keys after produce stays on the produced frame's devices.
    const sim::LocalInput after = recorded.keys(match.state);
    REQUIRE(after.cursor.has_value());
    CHECK(after.cursor.value().x.raw() == 40 * PIXEL);
    CHECK(recorded.frame_index() == 1);
    CHECK(recorded.produce(match.state).empty());
    CHECK(recorded.done());
}

TEST_CASE("RecordedInput keeps SHAPE_PREVIOUS and UNKNOWN_WA_52 on distinct slots") {
    InputMatch match;
    match.start_turn(1);
    match.team(1).block.weapon = sim::Weapon::GIRDER;
    match.team(1).transient.weapon_traits.uses_cursor = 1;
    match.team(1).unhashed.target_handle = 3;
    match.take_cursor(1, 100 * PIXEL, 50 * PIXEL);
    // Consume the initial cursor-placement command.
    static_cast<void>(match.produce());

    ActionFrame first;
    first.held.set(Action::SHAPE_PREVIOUS);
    first.held.set(Action::UNKNOWN_WA_52);
    ActionFrame repeat_other;
    repeat_other.held.set(Action::SHAPE_PREVIOUS);
    repeat_other.held.set(Action::UNKNOWN_WA_52);
    repeat_other.repeated.set(Action::UNKNOWN_WA_52);

    RecordedInput recorded(ActionLog{.frames = {first, repeat_other}}, 1, 0, true, true);
    same_events(recorded.input(), true);
    const std::vector<sim::Command> first_commands = recorded.produce(match.state);
    const auto shape_command = std::ranges::find(first_commands, sim::MessageId::SET_TARGET_HANDLE, &sim::Command::id);
    REQUIRE(shape_command != first_commands.end());
    CHECK(words(*shape_command) == std::vector<std::int32_t>{1, 2});

    // Repeating UNKNOWN_WA_52 must not free SHAPE_PREVIOUS's latch.
    CHECK(recorded.produce(match.state).empty());
    CHECK(recorded.done());
}

TEST_CASE("the controls of one team keep the keyboard as the player's other team starts its turn") {
    InputMatch match(2);
    match.team(2).block.player = match.state.settings.local_player;
    match.input.set_only_team(1);
    match.input.on_event(sim::TurnStarts{.team = 1});
    match.team(2).block.has_turn = 1;
    match.input.on_event(sim::TurnStarts{.team = 2});
    match.input.on_event(sim::CursorTaken{.team = 2, .x = 7 * PIXEL, .y = 9 * PIXEL});
    match.key(Key::LEFT, true);
    const std::vector<sim::Command> commands = match.input.produce(match.state, match.devices);
    CHECK(std::ranges::any_of(commands,
                              [](const sim::Command& command) { return command.id == sim::MessageId::WALK_LEFT; }));
    CHECK(match.input.team(1).keyboard.held());
    CHECK_FALSE(match.input.team(2).keyboard.held());
    CHECK_FALSE(match.input.team(2).aims_with_cursor);
}

TEST_CASE("ActionCapture leaves out what was held before the recording until it is let go") {
    InputMatch match;
    match.input = MatchInput(ActionReader(EdgeModel::WA, default_bindings()));
    match.start_turn(1);
    match.key(Key::SPACE, true);
    for (const Key held : {Key::LEFT, Key::RIGHT, Key::UP, Key::DOWN}) {
        match.key(held, true);
    }

    ActionCapture capture(match.input, true);
    const ActionFrame first = capture.sample(match.devices, {});
    CHECK_FALSE(first.held.test(Action::FIRE));
    CHECK(first.held.test(Action::WALK_LEFT));
    CHECK(first.held.test(Action::WALK_RIGHT));
    CHECK(first.held.test(Action::AIM_UP));
    CHECK(first.held.test(Action::AIM_DOWN));
    // The held key's own repeat is no press either.
    match.key(Key::SPACE, true);
    const ActionFrame repeated = capture.sample(match.devices, {});
    CHECK_FALSE(repeated.held.test(Action::FIRE));
    CHECK_FALSE(repeated.repeated.test(Action::FIRE));
    match.key(Key::SPACE, false);
    static_cast<void>(capture.sample(match.devices, {}));
    match.key(Key::SPACE, true);
    CHECK(capture.sample(match.devices, {}).held.test(Action::FIRE));
}

TEST_CASE("ActionCapture leaves out a control the weapon panel took until it is let go") {
    InputMatch match;
    match.input = MatchInput(ActionReader(EdgeModel::WA, default_bindings()));
    match.input.set_own_panel(true);
    ActionCapture capture(match.input);
    const auto south = [&](bool down) {
        static_cast<void>(match.devices.apply(GamepadButtonEvent{.button = GamepadButton::SOUTH, .down = down}));
    };

    // Shut, the gamepad's button fires.
    south(true);
    const ActionFrame fires = capture.sample(match.devices, {});
    CHECK(fires.held.test(Action::FIRE));
    CHECK_FALSE(fires.held.test(Action::PANEL_PICK));
    south(false);
    static_cast<void>(capture.sample(match.devices, {}));

    // Another input's panel opens: the same button picks there.
    WeaponPanel panel;
    FocusStack pointer_stack;
    panel.open_panel(pointer_stack);
    REQUIRE(panel.open());
    match.input.follow_panel(panel);
    south(true);
    const ActionFrame picks = capture.sample(match.devices, {});
    CHECK(picks.held.test(Action::PANEL_PICK));
    CHECK_FALSE(picks.held.test(Action::FIRE));

    // The pick shuts the panel with the button still down: it does not fire.
    panel.close(pointer_stack);
    match.input.follow_panel(panel);
    const ActionFrame shut = capture.sample(match.devices, {});
    CHECK_FALSE(shut.held.test(Action::FIRE));
    CHECK_FALSE(shut.held.test(Action::PANEL_PICK));
    south(false);
    static_cast<void>(capture.sample(match.devices, {}));
    south(true);
    CHECK(capture.sample(match.devices, {}).held.test(Action::FIRE));
}

TEST_CASE("MatchInput::follow_panel changes nothing for an input without a panel of its own") {
    InputMatch match;
    match.input = MatchInput(ActionReader(EdgeModel::WA, default_bindings()));
    WeaponPanel panel;
    FocusStack pointer_stack;
    panel.open_panel(pointer_stack);
    match.input.follow_panel(panel);
    static_cast<void>(match.devices.apply(GamepadButtonEvent{.button = GamepadButton::SOUTH, .down = true}));
    CHECK(match.input.reader().physical_held(match.devices, Action::FIRE));
    CHECK(match.input.reader().physical_held(match.devices, Action::PANEL_PICK));
}

TEST_CASE("RecordedInput::restart plays a new log with what the controls knew, every key let go") {
    InputMatch match = aiming_match();
    ActionCapture capture(match.input);
    match.set_state(sim::WormState::AIMING);
    match.team(1).unhashed.cursor_way = -1;
    match.team(1).unhashed.target_handle = 3;
    match.key(Key::LEFT, true);
    const ActionFrame walks = capture.sample(match.devices, {});
    match.key(Key::LEFT, false);
    match.button(MouseButton::LEFT, true);
    const ActionFrame clicks = capture.sample(match.devices, {});

    // The first log leaves the walk key down and the weapon's cursor taken.
    RecordedInput recorded(ActionLog{.frames = {walks}}, 1, 0, true, true);
    same_events(recorded.input(), true);
    static_cast<void>(recorded.produce(match.state));
    REQUIRE(recorded.done());

    recorded.restart(ActionLog{.frames = {clicks}});
    CHECK_FALSE(recorded.done());
    CHECK(recorded.frame_index() == 0);
    CHECK(recorded.log().frames == std::vector<ActionFrame>{clicks});
    const std::vector<sim::Command> commands = recorded.produce(match.state);
    // The click aims with the cursor the controls still hold, and nothing
    // walks.
    REQUIRE(commands.size() == 2);
    CHECK(commands.front().id == sim::MessageId::SET_TARGET);
    CHECK(commands.back().id == sim::MessageId::FIRE);
    CHECK(recorded.done());

    // New controls know of no cursor: the same click sets no target.
    RecordedInput fresh(ActionLog{.frames = {clicks}}, 1, 0, true, true);
    same_events(fresh.input());
    for (const sim::Command& command : fresh.produce(match.state)) {
        CHECK(command.id != sim::MessageId::SET_TARGET);
    }
}

TEST_CASE("RecordedInput::listen takes in what the match told the controls, and makes no command") {
    InputMatch match = aiming_match();
    ActionCapture capture(match.input);
    match.set_state(sim::WormState::AIMING);
    match.team(1).unhashed.cursor_way = -1;
    match.team(1).unhashed.target_handle = 3;
    match.button(MouseButton::LEFT, true);
    const ActionFrame clicks = capture.sample(match.devices, {});

    // The team plays no frame while its turn starts and its weapon takes the
    // cursor.
    RecordedInput recorded({}, 1, 0, true, true);
    same_events(recorded.input(), true);
    recorded.listen(match.state);
    CHECK(recorded.done());
    CHECK(recorded.frame_index() == 0);

    recorded.restart(ActionLog{.frames = {clicks}});
    const std::vector<sim::Command> commands = recorded.produce(match.state);
    REQUIRE(commands.size() == 2);
    CHECK(commands.front().id == sim::MessageId::SET_TARGET);
}

TEST_CASE("RecordedInput plays a frame pushed as it is taken, and keeps what it shows when asked") {
    InputMatch match;
    match.start_turn(1);
    ActionFrame pan;
    pan.motion = {.dx = 30, .dy = 0};
    const auto pushed = [&](bool shown) {
        RecordedInput recorded({}, 1, 0);
        recorded.set_shown(shown);
        recorded.input().on_event(sim::TurnStarts{.team = 1});
        CHECK(recorded.done());
        recorded.push(pan);
        CHECK_FALSE(recorded.done());
        static_cast<void>(recorded.produce(match.state));
        CHECK(recorded.done());
        CHECK(recorded.frame_index() == 1);
        CHECK(recorded.log().frames == std::vector<ActionFrame>{pan});
        return recorded.input().take_local_actions();
    };
    CHECK(pushed(false).empty());
    CHECK_FALSE(pushed(true).empty());
}

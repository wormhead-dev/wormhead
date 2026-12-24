// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/controls/commands/recorded_input.hh>

#include <wh/controls/actions/binding_set.hh>
#include <wh/controls/events/input_event.hh>

#include <utility>

namespace wh::controls {

namespace {

static_assert(ACTION_COUNT <= 255, "a recorded action needs its own keyboard control");

// Each action gets a control of its own in the synthetic bindings.
[[nodiscard]] constexpr Key synthetic_key(Action action) {
    return static_cast<Key>(static_cast<std::size_t>(std::to_underlying(action)) + 1);
}

[[nodiscard]] BindingSet synthetic_bindings() {
    BindingSet bindings;
    for (std::size_t index = 0; index < ACTION_COUNT; ++index) {
        const auto action = static_cast<Action>(index);
        bindings.bind(action, {{.control = Control(synthetic_key(action))}});
    }

    return bindings;
}

}  // namespace

std::optional<PointerButton> ActionCapture::pointer_button(Action action) {
    switch (action) {
    case Action::POINTER_PRIMARY:
        return PointerButton::PRIMARY;
    case Action::POINTER_SECONDARY:
        return PointerButton::SECONDARY;
    case Action::POINTER_TERTIARY:
        return PointerButton::TERTIARY;
    default:
        return std::nullopt;
    }
}

ActionFrame ActionCapture::sample(const Devices& devices, const EngineFrame& engine) {
    ActionFrame frame{.engine = engine, .motion = devices.motion()};
    const MatchInput& input = *input_;

    for (std::size_t index = 0; index < ACTION_COUNT; ++index) {
        const auto action = static_cast<Action>(index);
        bool held = false;

        if (const auto button = pointer_button(action)) {
            held = input.pointer().held(devices, *button);
        } else {
            held = input.reader().physical_held(devices, action);
        }

        if (!held) {
            continue;
        }

        frame.held.set(action);

        if (sampled_ && was_held_.test(action) && pointer_button(action) == std::nullopt) {
            for (const Trigger& trigger : input.reader().bindings().triggers(action)) {
                if (devices.strokes(trigger.control) > strokes_.at(trigger.control.index())) {
                    frame.repeated.set(action);
                    break;
                }
            }
        }
    }

    for (std::size_t index = 0; index < ACTION_COUNT; ++index) {
        const auto action = static_cast<Action>(index);
        if (pointer_button(action) != std::nullopt) {
            continue;
        }

        for (const Trigger& trigger : input.reader().bindings().triggers(action)) {
            strokes_.at(trigger.control.index()) = devices.strokes(trigger.control);
        }
    }

    was_held_ = frame.held;
    sampled_ = true;
    return frame;
}

RecordedInput::RecordedInput(ActionLog log, std::int32_t team, std::optional<std::int32_t> player, bool own_panel,
                             bool mouse_bound)
    : log_(std::move(log))
    , input_(ActionReader(EdgeModel::WA, synthetic_bindings())) {
    // Synthetic key events never reach the window's shortcuts.
    devices_.set_window({.shortcuts = false});
    input_.set_own_panel(own_panel);
    input_.set_mouse_bound(mouse_bound);
    input_.set_only_team(team);
    if (player) {
        input_.set_player(player);
    }
}

const ActionFrame& RecordedInput::current() const {
    static const ActionFrame EMPTY{};
    return next_ < log_.frames.size() ? log_.frames.at(next_) : EMPTY;
}

void RecordedInput::apply(const sim::MatchState& match) {
    if (applied_) {
        return;
    }

    if (finished_) {
        finished_ = false;
        applied_ = false;
    }

    const ActionFrame& frame = current();
    for (std::size_t index = 0; index < ACTION_COUNT; ++index) {
        const auto action = static_cast<Action>(index);
        const Control control(synthetic_key(action));
        const bool want = frame.held.test(action);
        const bool down = devices_.down(control);

        if (want && !down) {
            static_cast<void>(devices_.apply(KeyEvent{.key = synthetic_key(action), .down = true}));
        } else if (!want && down) {
            static_cast<void>(devices_.apply(KeyEvent{.key = synthetic_key(action), .down = false}));
        } else if (want && frame.repeated.test(action)) {
            static_cast<void>(devices_.apply(KeyEvent{.key = synthetic_key(action), .down = true}));
        }
    }

    static_cast<void>(devices_.apply(frame.motion));
    input_.frame(match, devices_, frame.engine);
    static_cast<void>(input_.take_local_actions());
    static_cast<void>(input_.take_chat());
    applied_ = true;
}

void RecordedInput::frame(const sim::MatchState& match) { apply(match); }

std::vector<sim::Command> RecordedInput::produce(const sim::MatchState& match) {
    apply(match);
    std::vector<sim::Command> commands = input_.produce(match, devices_);
    static_cast<void>(input_.take_cues());
    ++next_;
    applied_ = false;
    finished_ = true;
    return commands;
}

sim::LocalInput RecordedInput::keys(const sim::MatchState& match) {
    if (!finished_) {
        apply(match);
    }

    return input_.local_input(match, devices_);
}

}  // namespace wh::controls

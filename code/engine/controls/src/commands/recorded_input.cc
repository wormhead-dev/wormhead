// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/controls/commands/recorded_input.hh>

#include <wh/controls/actions/binding_set.hh>
#include <wh/controls/events/input_event.hh>

#include <utility>

namespace wh::controls {

namespace {

// USB HID usages 0x66..0xDF avoid lock keys, window shortcuts, and every key
// that shares a slot in Devices::slot() under EdgeModel::WA.
constexpr std::size_t FIRST_SYNTHETIC_KEY = 0x66;
constexpr std::size_t LAST_SYNTHETIC_KEY = 0xDF;
static_assert(FIRST_SYNTHETIC_KEY + ACTION_COUNT - 1 <= LAST_SYNTHETIC_KEY,
              "every recorded action needs its own unaliased keyboard control");

// Each action gets a control of its own in the synthetic bindings.
[[nodiscard]] constexpr Key synthetic_key(Action action) {
    return static_cast<Key>(FIRST_SYNTHETIC_KEY + static_cast<std::size_t>(std::to_underlying(action)));
}

[[nodiscard]] consteval bool synthetic_keys_distinct() {
    for (std::size_t first = 0; first < ACTION_COUNT; ++first) {
        const Key key = synthetic_key(static_cast<Action>(first));
        if (key == Key::NONE || key == Key::RIGHT_SHIFT || key == Key::RIGHT_CTRL || key == Key::RIGHT_ALT ||
            key == Key::KP_ENTER || key == Key::CAPS_LOCK || key == Key::SCROLL_LOCK || key == Key::NUM_LOCK) {
            return false;
        }

        for (std::size_t second = first + 1; second < ACTION_COUNT; ++second) {
            if (synthetic_key(static_cast<Action>(second)) == key) {
                return false;
            }
        }
    }

    return true;
}

static_assert(synthetic_keys_distinct(), "every recorded action needs its own unaliased keyboard control");

// What a worm does for as long as its key is down, whenever it was pressed.
[[nodiscard]] constexpr bool goes_on_held(Action action) {
    return action == Action::WALK_LEFT || action == Action::WALK_RIGHT || action == Action::AIM_UP ||
           action == Action::AIM_DOWN;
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
            // A press another context took is not this action's when that
            // context lets the control go: only its next press is.
            left_out_.set(action, input.reader().control_taken(devices, action));
            continue;
        }

        if (!sampled_ && only_new_presses_ && !goes_on_held(action)) {
            left_out_.set(action);
        }

        if (left_out_.test(action)) {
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

void RecordedInput::restart(ActionLog log) {
    log_ = std::move(log);
    next_ = 0;
    applied_ = false;
    finished_ = false;
    for (std::size_t index = 0; index < ACTION_COUNT; ++index) {
        const Key key = synthetic_key(static_cast<Action>(index));
        if (devices_.down(Control(key))) {
            static_cast<void>(devices_.apply(KeyEvent{.key = key, .down = false}));
        }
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
    if (!shown_) {
        static_cast<void>(input_.take_local_actions());
    }

    static_cast<void>(input_.take_chat());
    applied_ = true;
}

void RecordedInput::frame(const sim::MatchState& match) { apply(match); }

std::vector<sim::Command> RecordedInput::produce(const sim::MatchState& match) {
    apply(match);
    std::vector<sim::Command> commands = input_.produce(match, devices_);
    if (!shown_) {
        static_cast<void>(input_.take_cues());
    }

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

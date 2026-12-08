// SPDX-License-Identifier: GPL-3.0-or-later
#include <controls/control_rows.hh>

#include <wh/controls/actions/context.hh>
#include <wh/controls/actions/modifier.hh>
#include <wh/controls/actions/trigger.hh>
#include <wh/controls/devices/devices.hh>
#include <wh/controls/devices/stick_pointer.hh>
#include <wh/controls/events/control_name.hh>
#include <wh/controls/events/gamepad_axis.hh>
#include <wh/controls/events/gamepad_button.hh>
#include <wh/controls/events/key.hh>
#include <wh/controls/events/mouse_button.hh>

#include <algorithm>
#include <array>
#include <iterator>
#include <string>
#include <utility>
#include <vector>

namespace wh::app {

namespace {

using controls::Action;
using controls::Control;
using controls::ControlKind;
using controls::Key;

constexpr std::array WALK_LEFT{Action::WALK_LEFT, Action::DIRECTION_LEFT, Action::SHAPE_PREVIOUS};
constexpr std::array WALK_RIGHT{Action::WALK_RIGHT, Action::DIRECTION_RIGHT, Action::SHAPE_NEXT};
constexpr std::array AIM_UP{Action::AIM_UP};
constexpr std::array AIM_DOWN{Action::AIM_DOWN};
constexpr std::array JUMP_KEYS{Action::JUMP};
// The button that jumps backs out of the pause menu too.
constexpr std::array JUMP_PAD{Action::JUMP, Action::MENU_BACK};
constexpr std::array BACKFLIP{Action::BACKFLIP};
// WA's 15 is Space's too; what it does is not known yet.
constexpr std::array FIRE_KEYS{Action::FIRE, Action::UNKNOWN_WA_15, Action::SKIP_REPLAY};
constexpr std::array FIRE_PAD{Action::FIRE, Action::SKIP_REPLAY};
constexpr std::array NEXT_WORM{Action::NEXT_WORM};
constexpr std::array WEAPON_PANEL{Action::POINTER_SECONDARY};
constexpr std::array PICK{Action::POINTER_PRIMARY};
constexpr std::array SETTING{Action::WEAPON_SETTING_NEXT};
constexpr std::array BOUNCE{Action::BOUNCE_TOGGLE};
// WA's Shift does all three.
constexpr std::array KEEP_FACING_KEYS{Action::LOCK_FACING, Action::SPEED_MODIFIER, Action::CURSOR_FAST};
constexpr std::array KEEP_FACING_PAD{Action::LOCK_FACING};
// WA's Home does both.
constexpr std::array CENTRE_CAMERA_KEYS{Action::CAMERA_LOCK, Action::CENTRE_CAMERA};
constexpr std::array CENTRE_CAMERA_PAD{Action::CENTRE_CAMERA};
constexpr std::array INSTANT_REPLAY{Action::INSTANT_REPLAY};
constexpr std::array PAUSE_MENU{Action::PAUSE_MENU};
constexpr std::array ZOOM_IN{Action::ZOOM_IN};
constexpr std::array ZOOM_OUT{Action::ZOOM_OUT};
constexpr std::array MOVE_VIEW{Action::MOVE_VIEW};
constexpr std::array PANEL_LEFT{Action::PANEL_LEFT};
constexpr std::array PANEL_RIGHT{Action::PANEL_RIGHT};
constexpr std::array PANEL_UP{Action::PANEL_UP};
constexpr std::array PANEL_DOWN{Action::PANEL_DOWN};
constexpr std::array PANEL_PICK{Action::PANEL_PICK};
constexpr std::array PANEL_CLOSE{Action::PANEL_CLOSE};
constexpr std::array DETAIL_LEVEL{Action::CYCLE_BACKGROUND};
constexpr std::array WORM_TAGS{Action::CYCLE_WORM_LABELS};
constexpr std::array SEE_THROUGH_TAGS{Action::TOGGLE_TRANSPARENT_LABELS};
constexpr std::array ENERGY_BARS{Action::TOGGLE_ENERGY_BARS};
constexpr std::array PRECISE_CLOCKS{Action::TOGGLE_PRECISE_CLOCKS};
constexpr std::array SPEED_1{Action::REPLAY_SPEED_1};
constexpr std::array SPEED_2{Action::REPLAY_SPEED_2};
constexpr std::array SPEED_3{Action::REPLAY_SPEED_3};
constexpr std::array SPEED_4{Action::REPLAY_SPEED_4};
constexpr std::array SPEED_5{Action::REPLAY_SPEED_5};
constexpr std::array SPEED_6{Action::REPLAY_SPEED_6};
constexpr std::array SPEED_7{Action::REPLAY_SPEED_7};
constexpr std::array SPEED_8{Action::REPLAY_SPEED_8};
constexpr std::array SPEED_9{Action::REPLAY_SPEED_9};
constexpr std::array FASTER_SPEEDS{Action::REPLAY_SPEED_0};
constexpr std::array PAUSE_AND_STEP{Action::FRAME_STEP};
constexpr std::array MARK_FRAME{Action::MARK_FRAME};
constexpr std::array OPEN_CHAT{Action::OPEN_CHAT};
constexpr std::array CLOSE_CHAT{Action::CLOSE_CHAT};
constexpr std::array SHOW_HISTORY{Action::CHAT_HISTORY_OPEN};
constexpr std::array HIDE_HISTORY{Action::CHAT_HISTORY_CLOSE};
constexpr std::array MORE_LINES{Action::CHAT_MORE_LINES};
constexpr std::array FEWER_LINES{Action::CHAT_FEWER_LINES};

// On the keyboard WA's digits set the weapon's fuse or count, and - and +
// its bounce, keys no row changes; the gamepad's buttons step them. The
// mouse's wheel zooms whatever keys zoom too, and its motion moves the view.
constexpr std::array ROWS{
    ControlRow{.name = "Walk left", .keys = WALK_LEFT, .pad = WALK_LEFT},
    ControlRow{.name = "Walk right", .keys = WALK_RIGHT, .pad = WALK_RIGHT},
    ControlRow{.name = "Aim up", .keys = AIM_UP, .pad = AIM_UP},
    ControlRow{.name = "Aim down", .keys = AIM_DOWN, .pad = AIM_DOWN},
    ControlRow{.name = "Jump", .keys = JUMP_KEYS, .pad = JUMP_PAD},
    ControlRow{.name = "Backflip", .keys = BACKFLIP, .pad = BACKFLIP},
    ControlRow{.name = "Fire", .keys = FIRE_KEYS, .pad = FIRE_PAD},
    ControlRow{.name = "Next worm", .keys = NEXT_WORM, .pad = NEXT_WORM},
    ControlRow{.name = "Weapon panel", .keys = WEAPON_PANEL, .pad = WEAPON_PANEL},
    ControlRow{.name = "Pick and aim at", .keys = PICK, .pad = PICK},
    ControlRow{.name = "Next fuse or count", .pad = SETTING, .keys_fixed = "1 to 5"},
    ControlRow{.name = "Switch the bounce", .pad = BOUNCE, .keys_fixed = "- / +"},
    ControlRow{.name = "Keep facing", .keys = KEEP_FACING_KEYS, .pad = KEEP_FACING_PAD},
    ControlRow{.name = "Centre the camera", .keys = CENTRE_CAMERA_KEYS, .pad = CENTRE_CAMERA_PAD},
    ControlRow{.name = "Instant replay", .keys = INSTANT_REPLAY, .pad = INSTANT_REPLAY},
    ControlRow{.name = "Pause menu", .keys = PAUSE_MENU, .pad = PAUSE_MENU},
    ControlRow{.name = "Zoom in", .keys = ZOOM_IN, .pad = ZOOM_IN, .keys_also = "Mouse wheel up"},
    ControlRow{.name = "Zoom out", .keys = ZOOM_OUT, .pad = ZOOM_OUT, .keys_also = "Mouse wheel down"},
    ControlRow{.name = "Move the view", .pad = MOVE_VIEW, .keys_fixed = "Mouse", .stick = true},
    ControlRow{.name = "Weapon panel left", .keys = PANEL_LEFT, .pad = PANEL_LEFT, .part = ControlPart::PANEL},
    ControlRow{.name = "Weapon panel right", .keys = PANEL_RIGHT, .pad = PANEL_RIGHT, .part = ControlPart::PANEL},
    ControlRow{.name = "Weapon panel up", .keys = PANEL_UP, .pad = PANEL_UP, .part = ControlPart::PANEL},
    ControlRow{.name = "Weapon panel down", .keys = PANEL_DOWN, .pad = PANEL_DOWN, .part = ControlPart::PANEL},
    ControlRow{.name = "Weapon panel pick", .keys = PANEL_PICK, .pad = PANEL_PICK, .part = ControlPart::PANEL},
    ControlRow{.name = "Weapon panel close", .keys = PANEL_CLOSE, .pad = PANEL_CLOSE, .part = ControlPart::PANEL},
    ControlRow{.name = "Detail level", .keys = DETAIL_LEVEL, .pad = DETAIL_LEVEL, .screen = true},
    ControlRow{.name = "Worm tags", .keys = WORM_TAGS, .pad = WORM_TAGS, .screen = true},
    ControlRow{.name = "See-through tags", .keys = SEE_THROUGH_TAGS, .pad = SEE_THROUGH_TAGS, .screen = true},
    ControlRow{.name = "Energy bars", .keys = ENERGY_BARS, .pad = ENERGY_BARS, .screen = true},
    ControlRow{.name = "Precise clocks", .keys = PRECISE_CLOCKS, .pad = PRECISE_CLOCKS, .screen = true},
    // WA's playback speeds (PLAYBACK_SPEEDS), each halved with Keep facing's
    // Shift held, and with Faster speeds' 0 held the nine after them.
    ControlRow{.name = "Speed 1x", .keys = SPEED_1, .pad = SPEED_1, .replay = true},
    ControlRow{.name = "Speed 1.5x", .keys = SPEED_2, .pad = SPEED_2, .replay = true},
    ControlRow{.name = "Speed 2x", .keys = SPEED_3, .pad = SPEED_3, .replay = true},
    ControlRow{.name = "Speed 3x", .keys = SPEED_4, .pad = SPEED_4, .replay = true},
    ControlRow{.name = "Speed 4x", .keys = SPEED_5, .pad = SPEED_5, .replay = true},
    ControlRow{.name = "Speed 6x", .keys = SPEED_6, .pad = SPEED_6, .replay = true},
    ControlRow{.name = "Speed 8x", .keys = SPEED_7, .pad = SPEED_7, .replay = true},
    ControlRow{.name = "Speed 12x", .keys = SPEED_8, .pad = SPEED_8, .replay = true},
    ControlRow{.name = "Speed 16x", .keys = SPEED_9, .pad = SPEED_9, .replay = true},
    ControlRow{.name = "Faster speeds", .keys = FASTER_SPEEDS, .pad = FASTER_SPEEDS, .replay = true},
    ControlRow{.name = "Pause and step", .keys = PAUSE_AND_STEP, .pad = PAUSE_AND_STEP, .replay = true},
    ControlRow{.name = "Mark the frame", .keys = MARK_FRAME, .pad = MARK_FRAME, .replay = true},
    // The F-keys that put a player's name on the chat line, and the keys
    // that edit it, are the line's own, as in WA.
    ControlRow{.name = "Open the chat line", .keys = OPEN_CHAT, .pad = OPEN_CHAT, .chat = true},
    ControlRow{
        .name = "Close the chat line", .keys = CLOSE_CHAT, .pad = CLOSE_CHAT, .part = ControlPart::CHAT, .chat = true},
    ControlRow{.name = "Show chat history",
               .keys = SHOW_HISTORY,
               .pad = SHOW_HISTORY,
               .part = ControlPart::CHAT,
               .chat = true},
    ControlRow{.name = "Hide chat history",
               .keys = HIDE_HISTORY,
               .pad = HIDE_HISTORY,
               .part = ControlPart::CHAT,
               .chat = true},
    ControlRow{
        .name = "More chat lines", .keys = MORE_LINES, .pad = MORE_LINES, .part = ControlPart::CHAT, .chat = true},
    ControlRow{
        .name = "Fewer chat lines", .keys = FEWER_LINES, .pad = FEWER_LINES, .part = ControlPart::CHAT, .chat = true},
};

constexpr std::string_view NONE_TEXT = "None";
constexpr std::string_view LEFT_STICK = "Left stick";
constexpr std::string_view RIGHT_STICK = "Right stick";
constexpr std::string_view SEPARATOR = " / ";
constexpr std::string_view SHIFT_TEXT = "Shift+";
constexpr std::string_view CTRL_TEXT = "Ctrl+";
constexpr std::string_view ALT_TEXT = "Alt+";

std::span<const Action> actions_of(const ControlRow& row, ControlDevice device) {
    return device == ControlDevice::KEYBOARD ? row.keys : row.pad;
}

bool of_device(const controls::Trigger& trigger, ControlDevice device) { return device_of(trigger.control) == device; }

// Whether the two are one in a match: Right Shift is Left Shift there, the
// keypad's Enter is Return.
bool same_slot(Control one, Control other) { return controls::Devices::slot(one) == controls::Devices::slot(other); }

// Whether a modifier's two needs can both be met: held, or not, or either.
bool together(controls::Modifier one, controls::Modifier other) {
    return one == controls::Modifier::ANY || other == controls::Modifier::ANY || one == other;
}

// Whether one press fires both in a match: the same control, with the Shift,
// Ctrl and Alt both may have.
bool overlap(const controls::Trigger& one, const controls::Trigger& other) {
    return same_slot(one.control, other.control) && together(one.shift, other.shift) &&
           together(one.ctrl, other.ctrl) && together(one.alt, other.alt);
}

controls::Modifier needed(bool held) { return held ? controls::Modifier::DOWN : controls::Modifier::UP; }

// `control` pressed for row `row` with `held` held: on a row that keeps
// modifiers a key that isn't one needs the modifiers as they were, and any
// other control has none of its own.
controls::Trigger pressed_as(const ControlRow& row, Control control, HeldModifiers held) {
    if (!keeps_modifiers(row) || !control.is_key() || is_modifier(control)) {
        return {.control = control};
    }

    return {.control = control, .shift = needed(held.shift), .ctrl = needed(held.ctrl), .alt = needed(held.alt)};
}

// A stick's four directions.
std::vector<Control> directions(controls::GamepadAxis x_axis, controls::GamepadAxis y_axis) {
    return {Control::axis(x_axis, false), Control::axis(x_axis, true), Control::axis(y_axis, false),
            Control::axis(y_axis, true)};
}

bool in_a_row(Action action) {
    return std::ranges::any_of(ROWS, [action](const ControlRow& row) {
        return std::ranges::contains(row.keys, action) || std::ranges::contains(row.pad, action);
    });
}

// Whether a match's action no row shows holds `pressed`: a weapon's key, a
// fuse's digit. The chat line's own and the actions of the game itself, which
// the chat holds Ctrl and Alt for, take the keys in other ways, so they leave
// them free.
bool held_elsewhere(const controls::BindingSet& set, const controls::Trigger& pressed) {
    for (std::size_t index = 0; index < controls::ACTION_COUNT; ++index) {
        const auto action = static_cast<Action>(index);
        const controls::Context context = controls::context_of(action);
        if (context == controls::Context::GAME || context == controls::Context::CHAT ||
            context == controls::Context::PANEL || action == Action::AIM_HOLD || in_a_row(action)) {
            continue;
        }

        if (std::ranges::any_of(set.triggers(action),
                                [&pressed](const controls::Trigger& trigger) { return overlap(trigger, pressed); })) {
            return true;
        }
    }

    return false;
}

// Whether `key` types a character on the chat line: a letter, a digit,
// Space, a mark, or one of the keypad's but Enter.
bool types(Control key) {
    if (!key.is_key()) {
        return false;
    }

    const Key typed = key.key();
    const auto within = [typed](Key first, Key last) {
        return std::to_underlying(typed) >= std::to_underlying(first) &&
               std::to_underlying(typed) <= std::to_underlying(last);
    };
    return (within(Key::A, Key::DIGIT_0) || within(Key::SPACE, Key::SLASH) || within(Key::KP_DIVIDE, Key::KP_PERIOD) ||
            typed == Key::NON_US_BACKSLASH) &&
           typed != Key::KP_ENTER;
}

// Whether the open chat line takes `pressed` for its own, as the line reads the
// chat's keys while it is open: a key that types with neither Ctrl nor Alt
// held, or with both, which Windows' AltGr is (Ctrl+Alt+A types ą on a Polish
// keyboard), or one of the line's editing keys or the F-keys that put a
// player's name on it.
bool line_takes(const controls::BindingSet& set, const controls::Trigger& pressed) {
    const bool ctrl = pressed.ctrl == controls::Modifier::DOWN;
    const bool alt = pressed.alt == controls::Modifier::DOWN;
    if (types(pressed.control) && ctrl == alt) {
        return true;
    }

    const auto first_target = static_cast<std::size_t>(std::to_underlying(Action::CHAT_TARGET_1));
    const auto last_target = static_cast<std::size_t>(std::to_underlying(Action::CHAT_TARGET_MODIFIER));
    for (std::size_t index = 0; index < controls::ACTION_COUNT; ++index) {
        const auto action = static_cast<Action>(index);
        const bool edits = controls::context_of(action) == controls::Context::CHAT && !in_a_row(action);
        const bool names = index >= first_target && index <= last_target;
        if ((edits || names) && std::ranges::any_of(set.triggers(action), [&pressed](const controls::Trigger& trigger) {
                return overlap(trigger, pressed);
            })) {
            return true;
        }
    }

    return false;
}

// The aim's hold, as WA's Up and Down hold it: the aim rows' keys, then
// their other controls.
void hold_aim_with_its_rows(controls::BindingSet& set) {
    std::vector<controls::Trigger> hold;
    for (const bool keys : {true, false}) {
        for (const Action aim : {Action::AIM_UP, Action::AIM_DOWN}) {
            for (const controls::Trigger& trigger : set.triggers(aim)) {
                if (of_device(trigger, ControlDevice::KEYBOARD) == keys) {
                    hold.push_back(trigger);
                }
            }
        }
    }

    set.bind(Action::AIM_HOLD, std::move(hold));
}

struct Label {
    Key key;
    std::string_view text;
};

// The keys whose names in a bindings file are not what the page shows.
constexpr std::array KEY_LABELS{
    Label{.key = Key::DIGIT_1, .text = "1"},
    Label{.key = Key::DIGIT_2, .text = "2"},
    Label{.key = Key::DIGIT_3, .text = "3"},
    Label{.key = Key::DIGIT_4, .text = "4"},
    Label{.key = Key::DIGIT_5, .text = "5"},
    Label{.key = Key::DIGIT_6, .text = "6"},
    Label{.key = Key::DIGIT_7, .text = "7"},
    Label{.key = Key::DIGIT_8, .text = "8"},
    Label{.key = Key::DIGIT_9, .text = "9"},
    Label{.key = Key::DIGIT_0, .text = "0"},
    Label{.key = Key::RETURN, .text = "Enter"},
    Label{.key = Key::KP_ENTER, .text = "Keypad Enter"},
    Label{.key = Key::MINUS, .text = "-"},
    Label{.key = Key::EQUALS, .text = "="},
    Label{.key = Key::LEFT_BRACKET, .text = "["},
    Label{.key = Key::RIGHT_BRACKET, .text = "]"},
    Label{.key = Key::BACKSLASH, .text = "\\"},
    Label{.key = Key::SEMICOLON, .text = ";"},
    Label{.key = Key::APOSTROPHE, .text = "'"},
    Label{.key = Key::GRAVE, .text = "`"},
    Label{.key = Key::COMMA, .text = ","},
    Label{.key = Key::PERIOD, .text = "."},
    Label{.key = Key::SLASH, .text = "/"},
    Label{.key = Key::KP_DIVIDE, .text = "Keypad /"},
    Label{.key = Key::KP_MULTIPLY, .text = "Keypad *"},
    Label{.key = Key::KP_MINUS, .text = "Keypad -"},
    Label{.key = Key::KP_PLUS, .text = "Keypad +"},
    Label{.key = Key::KP_PERIOD, .text = "Keypad ."},
    Label{.key = Key::NON_US_HASH, .text = "#"},
    Label{.key = Key::NON_US_BACKSLASH, .text = "\\ (left)"},
    Label{.key = Key::LEFT_GUI, .text = "Left Windows"},
    Label{.key = Key::RIGHT_GUI, .text = "Right Windows"},
    Label{.key = Key::APPLICATION, .text = "Menu"},
};

// A controller's buttons by the labels most pads print (Xbox's).
constexpr std::array<std::string_view, controls::GAMEPAD_BUTTON_COUNT> PAD_BUTTON_LABELS{
    "A",  "B",  "X",        "Y",          "View",       "Guide",      "Start", "Left stick click", "Right stick click",
    "LB", "RB", "D-pad up", "D-pad down", "D-pad left", "D-pad right"};
// Each axis's negative and positive directions.
constexpr std::array<std::array<std::string_view, 2>, controls::GAMEPAD_AXIS_COUNT> PAD_AXIS_LABELS{{
    {"Left stick left", "Left stick right"},
    {"Left stick up", "Left stick down"},
    {"Right stick left", "Right stick right"},
    {"Right stick up", "Right stick down"},
    {"LT", "LT"},
    {"RT", "RT"},
}};
constexpr std::array<std::string_view, controls::MOUSE_BUTTON_COUNT> MOUSE_LABELS{
    "Left mouse button", "Right mouse button", "Middle mouse button", "Mouse back", "Mouse forward"};

bool is_lower(char letter) { return letter >= 'a' && letter <= 'z'; }

bool starts_word(char letter) { return (letter >= 'A' && letter <= 'Z') || (letter >= '0' && letter <= '9'); }

// "LeftShift" as "Left Shift", "Kp5" as "Keypad 5": a space before each
// capital or digit that follows a small letter.
std::string spaced(std::string_view name) {
    constexpr std::string_view KEYPAD = "Kp";
    std::string text;
    if (name.starts_with(KEYPAD)) {
        text = "Keypad";
        name.remove_prefix(KEYPAD.size());
    }

    for (const char letter : name) {
        if (starts_word(letter) && !text.empty() && is_lower(text.back())) {
            text += ' ';
        }

        text += letter;
    }

    return text;
}

// What a match would take for `taken` off the `device` actions of every
// other row of the same part; a stick's row, which is no
// part's, gives up its stick to any of the stick's directions, and a stick's
// row takes its stick off every row.
void take_off_other_rows(controls::BindingSet& set, std::size_t row, ControlDevice device,
                         std::span<const controls::Trigger> taken) {
    const auto stick = controls::stick_of(taken.front().control);
    for (std::size_t other = 0; other < ROWS.size(); ++other) {
        const bool views = ROWS[row].stick || ROWS[other].stick;
        if (other == row || (!views && ROWS[other].part != ROWS[row].part)) {
            continue;
        }

        for (const Action action : actions_of(ROWS[other], device)) {
            std::vector<controls::Trigger> kept(set.triggers(action).begin(), set.triggers(action).end());
            std::erase_if(kept, [&](const controls::Trigger& trigger) {
                if (ROWS[other].stick) {
                    return stick.has_value() && controls::stick_of(trigger.control) == stick;
                }

                return std::ranges::any_of(taken,
                                           [&trigger](const controls::Trigger& one) { return overlap(trigger, one); });
            });
            set.bind(action, std::move(kept));
        }
    }
}

// Row `row`'s `device` actions bound to `bound` alone, the other device's
// controls kept, the keys first as WA's are; the aim's hold after them.
void put_on_row(controls::BindingSet& set, std::size_t row, ControlDevice device, const controls::Trigger& bound) {
    for (const Action action : actions_of(ROWS[row], device)) {
        std::vector<controls::Trigger> triggers;
        if (device == ControlDevice::KEYBOARD) {
            triggers.push_back(bound);
        }

        std::ranges::copy_if(set.triggers(action), std::back_inserter(triggers),
                             [device](const controls::Trigger& trigger) { return !of_device(trigger, device); });
        if (device == ControlDevice::GAMEPAD) {
            triggers.push_back(bound);
        }

        set.bind(action, std::move(triggers));
    }

    hold_aim_with_its_rows(set);
}

// A stick's row takes the whole of `stick`, each of its directions, named
// by its first.
bool bind_stick_row(controls::BindingSet& set, std::size_t row, const controls::StickPointerOptions& stick) {
    std::vector<controls::Trigger> taken;
    for (const Control direction : directions(stick.x_axis, stick.y_axis)) {
        taken.push_back({.control = direction});
    }

    if (std::ranges::any_of(taken, [&set](const controls::Trigger& one) { return held_elsewhere(set, one); })) {
        return false;
    }

    take_off_other_rows(set, row, ControlDevice::GAMEPAD, taken);
    put_on_row(set, row, ControlDevice::GAMEPAD, {.control = Control::axis(stick.x_axis, true)});
    return true;
}

bool bind_control_row(controls::BindingSet& set, std::size_t row, ControlDevice device,
                      const controls::Trigger& pressed) {
    // The panel's keys may be what the match keeps, as it takes them while
    // it is open, and a replay's too, as the match's play no part in it:
    // WA's digits set a fuse in a match and the speed in a replay.
    const ControlPart part = ROWS[row].part;
    if ((part != ControlPart::PANEL && !ROWS[row].replay && held_elsewhere(set, pressed)) ||
        (part == ControlPart::CHAT && line_takes(set, pressed))) {
        return false;
    }

    const std::array taken{pressed};
    take_off_other_rows(set, row, device, taken);
    put_on_row(set, row, device, pressed);
    return true;
}

// The Shift, Ctrl and Alt `trigger` needs, as the page writes them before
// its control.
std::string modifiers_text(const controls::Trigger& trigger) {
    std::string text;
    for (const auto& [modifier, name] :
         {std::pair(trigger.ctrl, CTRL_TEXT), std::pair(trigger.shift, SHIFT_TEXT), std::pair(trigger.alt, ALT_TEXT)}) {
        if (modifier == controls::Modifier::DOWN) {
            text += name;
        }
    }

    return text;
}

}  // namespace

std::span<const ControlRow> control_rows() { return ROWS; }

bool keeps_modifiers(const ControlRow& row) { return row.screen || row.chat; }

bool is_modifier(Control key) {
    if (!key.is_key()) {
        return false;
    }

    switch (key.key()) {
    case Key::LEFT_SHIFT:
    case Key::RIGHT_SHIFT:
    case Key::LEFT_CTRL:
    case Key::RIGHT_CTRL:
    case Key::LEFT_ALT:
    case Key::RIGHT_ALT:
        return true;
    default:
        return false;
    }
}

ControlDevice device_of(Control control) {
    switch (control.kind()) {
    case ControlKind::KEY:
    case ControlKind::MOUSE_BUTTON:
        return ControlDevice::KEYBOARD;
    default:
        return ControlDevice::GAMEPAD;
    }
}

bool bindable(Control control, const ControlRow& row, ControlDevice device) {
    if (device_of(control) != device) {
        return false;
    }

    if (row.stick) {
        return controls::stick_of(control).has_value();
    }

    switch (control.kind()) {
    case ControlKind::KEY:
        return control.key() != Key::NONE && control.key() != Key::ESCAPE;
    case ControlKind::GAMEPAD_BUTTON:
        // The system or Steam takes the Guide button before the app hears it.
        return static_cast<controls::GamepadButton>(control.code()) != controls::GamepadButton::GUIDE;
    default:
        return true;
    }
}

bool bind_row(controls::BindingSet& set, std::size_t row, ControlDevice device, Control control, HeldModifiers held) {
    if (row >= ROWS.size() || actions_of(ROWS[row], device).empty() || !bindable(control, ROWS[row], device)) {
        return false;
    }

    if (const auto stick = controls::stick_of(control); ROWS[row].stick && stick) {
        return bind_stick_row(set, row, *stick);
    }

    return bind_control_row(set, row, device, pressed_as(ROWS[row], control, held));
}

bool row_has(const controls::BindingSet& set, std::size_t row, ControlDevice device, Control control,
             HeldModifiers held) {
    if (row >= ROWS.size()) {
        return false;
    }

    const std::span<const Action> actions = actions_of(ROWS[row], device);
    if (actions.empty()) {
        return false;
    }

    const auto stick = controls::stick_of(control);
    const controls::Trigger pressed = pressed_as(ROWS[row], control, held);
    return std::ranges::any_of(set.triggers(actions.front()), [&](const controls::Trigger& trigger) {
        if (ROWS[row].stick) {
            return stick.has_value() && controls::stick_of(trigger.control) == stick;
        }

        return of_device(trigger, device) && overlap(trigger, pressed);
    });
}

std::string control_label(Control control) {
    switch (control.kind()) {
    case ControlKind::KEY: {
        const auto label = std::ranges::find(KEY_LABELS, control.key(), &Label::key);
        return label != KEY_LABELS.end() ? std::string(label->text) : spaced(controls::control_name(control));
    }
    case ControlKind::MOUSE_BUTTON:
        return std::string(MOUSE_LABELS.at(control.code()));
    case ControlKind::GAMEPAD_BUTTON:
        return std::string(PAD_BUTTON_LABELS.at(control.code()));
    case ControlKind::GAMEPAD_AXIS_NEGATIVE:
        return std::string(PAD_AXIS_LABELS.at(control.code())[0]);
    default:  // GAMEPAD_AXIS_POSITIVE
        return std::string(PAD_AXIS_LABELS.at(control.code())[1]);
    }
}

std::string row_text(const controls::BindingSet& set, std::size_t row, ControlDevice device) {
    if (row >= ROWS.size()) {
        return std::string(NONE_TEXT);
    }

    const std::span<const Action> actions = actions_of(ROWS[row], device);
    if (actions.empty()) {
        return std::string(ROWS[row].keys_fixed);
    }

    if (ROWS[row].stick && device == ControlDevice::GAMEPAD) {
        for (const controls::Trigger& trigger : set.triggers(actions.front())) {
            if (const auto stick = controls::stick_of(trigger.control)) {
                return std::string(stick->x_axis == controls::GamepadAxis::LEFT_X ? LEFT_STICK : RIGHT_STICK);
            }
        }

        return std::string(NONE_TEXT);
    }

    std::string text(device == ControlDevice::KEYBOARD ? ROWS[row].keys_also : std::string_view());
    for (const controls::Trigger& trigger : set.triggers(actions.front())) {
        if (!of_device(trigger, device)) {
            continue;
        }

        if (!text.empty()) {
            text += SEPARATOR;
        }

        text += modifiers_text(trigger) + control_label(trigger.control);
    }

    return text.empty() ? std::string(NONE_TEXT) : text;
}

}  // namespace wh::app

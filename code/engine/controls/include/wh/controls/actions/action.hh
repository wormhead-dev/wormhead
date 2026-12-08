// SPDX-License-Identifier: GPL-3.0-or-later
// What the player means: the game's input vocabulary, named after what happens.
// Each action belongs to a context and answers by a rule (action_rule.hh); its
// keys come from a binding set. WA.exe's 111 action numbers map onto these in
// the WA profile (profile/wa_actions.hh). Actions whose meaning in WA.exe is
// not known yet are UNKNOWN_WA_<number>.
#pragma once

#include <wh/controls/actions/action_rule.hh>
#include <wh/controls/actions/context.hh>

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string_view>

namespace wh::controls {

enum class Action : std::uint8_t {
    // The turn's worm and its weapon keys.
    NEXT_WORM,
    FIRE,
    JUMP,
    BACKFLIP,
    WALK_LEFT,
    WALK_RIGHT,
    AIM_UP,
    AIM_DOWN,
    AIM_HOLD,       // holds the aim still in worm state WALKING
    LOCK_FACING,    // with a movement key: the worm keeps facing its way
    POSITION_LOCK,
    WEAPON_SETTING_0,  // a weapon's fuse or count: the digits
    WEAPON_SETTING_1,
    WEAPON_SETTING_2,
    WEAPON_SETTING_3,
    WEAPON_SETTING_4,
    WEAPON_SETTING_5,
    WEAPON_SETTING_6,
    WEAPON_SETTING_7,
    WEAPON_SETTING_8,
    WEAPON_SETTING_9,
    WEAPON_SETTING_10,
    BOUNCE_LOW,
    BOUNCE_HIGH,
    WEAPON_GROUP_0,
    WEAPON_GROUP_1,
    WEAPON_GROUP_2,
    WEAPON_GROUP_3,
    WEAPON_GROUP_4,
    WEAPON_GROUP_5,
    WEAPON_GROUP_6,
    WEAPON_GROUP_7,
    WEAPON_GROUP_8,
    WEAPON_GROUP_9,
    WEAPON_GROUP_10,
    WEAPON_GROUP_11,
    WEAPON_GROUP_12,
    // Aiming with the cursor.
    DIRECTION_LEFT,
    DIRECTION_RIGHT,
    SHAPE_PREVIOUS,  // the girder's shapes
    SHAPE_NEXT,
    CURSOR_FAST,     // the cursor moves four times as far
    // The camera.
    CENTRE_CAMERA,
    CAMERA_LOCK,
    TOGGLE_ENERGY_BARS,
    CAMERA_SCROLL_LOCK,
    // The screen.
    CYCLE_BACKGROUND,
    CYCLE_WORM_LABELS,
    TOGGLE_TRANSPARENT_LABELS,  // see-through name and health tags (Options\InfoTransparency)
    TOGGLE_PRECISE_CLOCKS,  // Options\InfoSpy
    // The instant replay and playback.
    INSTANT_REPLAY,
    SKIP_REPLAY,
    SPEED_MODIFIER,
    FRAME_STEP,
    MARK_FRAME,  // the frame a restart plays fast to
    REPLAY_SPEED_0,
    REPLAY_SPEED_1,
    REPLAY_SPEED_2,
    REPLAY_SPEED_3,
    REPLAY_SPEED_4,
    REPLAY_SPEED_5,
    REPLAY_SPEED_6,
    REPLAY_SPEED_7,
    REPLAY_SPEED_8,
    REPLAY_SPEED_9,
    // The chat line and its scroll-back.
    OPEN_CHAT,
    TEXT_LEFT,
    TEXT_RIGHT,
    TEXT_DELETE,
    TEXT_BACKSPACE,
    TEXT_HOME,
    TEXT_END,
    TEXT_PASTE,
    TEXT_WORD_LEFT,
    TEXT_WORD_RIGHT,
    TEXT_DELETE_WORD,
    TEXT_BACKSPACE_WORD,
    CHAT_HISTORY_OPEN,
    CHAT_HISTORY_CLOSE,
    CHAT_MORE_LINES,
    CHAT_FEWER_LINES,
    // The menu and the window.
    PAUSE_MENU,
    MINIMIZE,
    // Not known yet: what the game does with them.
    UNKNOWN_WA_15,
    UNKNOWN_WA_45,
    UNKNOWN_WA_46,
    UNKNOWN_WA_48,
    UNKNOWN_WA_52,
    // The chat line's: the F-keys' whisper targets (with the modifier, a
    // player heard or not), and its closing.
    CHAT_TARGET_1,
    CHAT_TARGET_2,
    CHAT_TARGET_3,
    CHAT_TARGET_4,
    CHAT_TARGET_5,
    CHAT_TARGET_6,
    CHAT_TARGET_7,
    CHAT_TARGET_8,
    CHAT_TARGET_9,
    CHAT_TARGET_10,
    CHAT_TARGET_11,
    CHAT_TARGET_12,
    CHAT_TARGET_MODIFIER,
    CLOSE_CHAT,
    // wh-controls's own, which WA.exe has no number for: a game controller's
    // way to what WA.exe asks of the mouse and the digits. WA's keys leave
    // them unbound (profile/wa_bindings.hh), so its matches never ask them.
    //
    // Controls standing in for the pointer's buttons, besides the mouse's
    // own unless the front end binds those too (MatchInput::set_mouse_bound;
    // devices/pointer.hh; their modifiers are not tested): the left
    // button picks from the panel, places a target and drags the camera,
    // the right one opens the panel, the middle one hurries the cursor.
    POINTER_PRIMARY,
    POINTER_SECONDARY,
    POINTER_TERTIARY,
    // The weapon's fuse or count one step on, from the last back to the
    // first, as the digits set them (weapon_keys.cc); the bounce turned
    // over, as - and + set it.
    WEAPON_SETTING_NEXT,
    BOUNCE_TOGGLE,
    // Back out of the pause menu: its question answered no, or the menu
    // closed, as a second Escape does.
    MENU_BACK,
    // A front end's own weapon panel (MatchInput::set_own_panel), while it
    // is open: the lit cell a cell over, picked, or the panel closed.
    PANEL_LEFT,
    PANEL_RIGHT,
    PANEL_UP,
    PANEL_DOWN,
    PANEL_PICK,
    PANEL_CLOSE,
    // A front end's own view of the match: zoomed in or out while held, and
    // the stick that moves the pointer, as one of its directions names it.
    // WA.exe has none of these.
    ZOOM_IN,
    ZOOM_OUT,
    MOVE_VIEW,
};

inline constexpr std::size_t ACTION_COUNT = static_cast<std::size_t>(Action::MOVE_VIEW) + 1;

// A front end's own weapon panel's actions, which Context::PANEL holds.
inline constexpr std::array PANEL_ACTIONS{Action::PANEL_LEFT, Action::PANEL_RIGHT, Action::PANEL_UP,
                                          Action::PANEL_DOWN, Action::PANEL_PICK,  Action::PANEL_CLOSE};

// The action's name in a bindings file: its enumerator in lower case
// ("walk_left").
[[nodiscard]] std::string_view action_name(Action action);
// The action of a name, or nothing.
[[nodiscard]] std::optional<Action> action_named(std::string_view name);
[[nodiscard]] Context context_of(Action action);
[[nodiscard]] ActionRule rule_of(Action action);

}  // namespace wh::controls

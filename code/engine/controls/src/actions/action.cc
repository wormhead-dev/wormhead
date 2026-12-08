// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/controls/actions/action.hh>

#include <array>
#include <utility>

namespace wh::controls {

namespace {

struct ActionInfo {
    Action action;
    std::string_view name;
    Context context;
    ActionRule rule;
};

// clang-format off: one action a line reads as the table it is.
constexpr std::array<ActionInfo, ACTION_COUNT> ACTIONS{{
    {Action::NEXT_WORM, "next_worm", Context::MATCH, ActionRule::FIRST_TRIGGER},
    {Action::FIRE, "fire", Context::MATCH, ActionRule::FIRST_TRIGGER},
    {Action::JUMP, "jump", Context::MATCH, ActionRule::FIRST_TRIGGER},
    {Action::BACKFLIP, "backflip", Context::MATCH, ActionRule::FIRST_TRIGGER},
    {Action::WALK_LEFT, "walk_left", Context::MATCH, ActionRule::FIRST_TRIGGER},
    {Action::WALK_RIGHT, "walk_right", Context::MATCH, ActionRule::FIRST_TRIGGER},
    {Action::AIM_UP, "aim_up", Context::MATCH, ActionRule::FIRST_TRIGGER},
    {Action::AIM_DOWN, "aim_down", Context::MATCH, ActionRule::FIRST_TRIGGER},
    {Action::AIM_HOLD, "aim_hold", Context::MATCH, ActionRule::FIRST_TRIGGER},
    {Action::LOCK_FACING, "lock_facing", Context::MATCH, ActionRule::FIRST_TRIGGER},
    {Action::POSITION_LOCK, "position_lock", Context::MATCH, ActionRule::FIRST_TRIGGER},
    {Action::WEAPON_SETTING_0, "weapon_setting_0", Context::MATCH, ActionRule::FIRST_TRIGGER},
    {Action::WEAPON_SETTING_1, "weapon_setting_1", Context::MATCH, ActionRule::FIRST_TRIGGER},
    {Action::WEAPON_SETTING_2, "weapon_setting_2", Context::MATCH, ActionRule::FIRST_TRIGGER},
    {Action::WEAPON_SETTING_3, "weapon_setting_3", Context::MATCH, ActionRule::FIRST_TRIGGER},
    {Action::WEAPON_SETTING_4, "weapon_setting_4", Context::MATCH, ActionRule::FIRST_TRIGGER},
    {Action::WEAPON_SETTING_5, "weapon_setting_5", Context::MATCH, ActionRule::FIRST_TRIGGER},
    {Action::WEAPON_SETTING_6, "weapon_setting_6", Context::MATCH, ActionRule::FIRST_TRIGGER},
    {Action::WEAPON_SETTING_7, "weapon_setting_7", Context::MATCH, ActionRule::FIRST_TRIGGER},
    {Action::WEAPON_SETTING_8, "weapon_setting_8", Context::MATCH, ActionRule::FIRST_TRIGGER},
    {Action::WEAPON_SETTING_9, "weapon_setting_9", Context::MATCH, ActionRule::FIRST_TRIGGER},
    {Action::WEAPON_SETTING_10, "weapon_setting_10", Context::MATCH, ActionRule::FIRST_TRIGGER},
    {Action::BOUNCE_LOW, "bounce_low", Context::MATCH, ActionRule::FIRST_TRIGGER},
    {Action::BOUNCE_HIGH, "bounce_high", Context::MATCH, ActionRule::FIRST_TRIGGER},
    {Action::WEAPON_GROUP_0, "weapon_group_0", Context::MATCH, ActionRule::FIRST_TRIGGER},
    {Action::WEAPON_GROUP_1, "weapon_group_1", Context::MATCH, ActionRule::FIRST_TRIGGER},
    {Action::WEAPON_GROUP_2, "weapon_group_2", Context::MATCH, ActionRule::FIRST_TRIGGER},
    {Action::WEAPON_GROUP_3, "weapon_group_3", Context::MATCH, ActionRule::FIRST_TRIGGER},
    {Action::WEAPON_GROUP_4, "weapon_group_4", Context::MATCH, ActionRule::FIRST_TRIGGER},
    {Action::WEAPON_GROUP_5, "weapon_group_5", Context::MATCH, ActionRule::FIRST_TRIGGER},
    {Action::WEAPON_GROUP_6, "weapon_group_6", Context::MATCH, ActionRule::FIRST_TRIGGER},
    {Action::WEAPON_GROUP_7, "weapon_group_7", Context::MATCH, ActionRule::FIRST_TRIGGER},
    {Action::WEAPON_GROUP_8, "weapon_group_8", Context::MATCH, ActionRule::FIRST_TRIGGER},
    {Action::WEAPON_GROUP_9, "weapon_group_9", Context::MATCH, ActionRule::FIRST_TRIGGER},
    {Action::WEAPON_GROUP_10, "weapon_group_10", Context::MATCH, ActionRule::FIRST_TRIGGER},
    {Action::WEAPON_GROUP_11, "weapon_group_11", Context::MATCH, ActionRule::FIRST_TRIGGER},
    {Action::WEAPON_GROUP_12, "weapon_group_12", Context::MATCH, ActionRule::FIRST_TRIGGER},
    {Action::DIRECTION_LEFT, "direction_left", Context::CURSOR, ActionRule::FIRST_TRIGGER},
    {Action::DIRECTION_RIGHT, "direction_right", Context::CURSOR, ActionRule::FIRST_TRIGGER},
    {Action::SHAPE_PREVIOUS, "shape_previous", Context::CURSOR, ActionRule::FIRST_TRIGGER},
    {Action::SHAPE_NEXT, "shape_next", Context::CURSOR, ActionRule::FIRST_TRIGGER},
    {Action::CURSOR_FAST, "cursor_fast", Context::CURSOR, ActionRule::FIRST_TRIGGER},
    {Action::CENTRE_CAMERA, "centre_camera", Context::CAMERA, ActionRule::FIRST_TRIGGER},
    {Action::CAMERA_LOCK, "camera_lock", Context::CAMERA, ActionRule::CONTROL_LOCKS},
    {Action::TOGGLE_ENERGY_BARS, "toggle_energy_bars", Context::CAMERA, ActionRule::FIRST_TRIGGER},
    {Action::CAMERA_SCROLL_LOCK, "camera_scroll_lock", Context::CAMERA, ActionRule::LOCK_LIGHT},
    {Action::CYCLE_BACKGROUND, "cycle_background", Context::HUD, ActionRule::FIRST_TRIGGER},
    {Action::CYCLE_WORM_LABELS, "cycle_worm_labels", Context::HUD, ActionRule::FIRST_TRIGGER},
    {Action::TOGGLE_TRANSPARENT_LABELS, "toggle_transparent_labels", Context::HUD, ActionRule::FIRST_TRIGGER},
    {Action::TOGGLE_PRECISE_CLOCKS, "toggle_precise_clocks", Context::HUD, ActionRule::FIRST_TRIGGER},
    {Action::INSTANT_REPLAY, "instant_replay", Context::REPLAY, ActionRule::FIRST_TRIGGER},
    {Action::SKIP_REPLAY, "skip_replay", Context::REPLAY, ActionRule::FIRST_TRIGGER},
    {Action::SPEED_MODIFIER, "speed_modifier", Context::REPLAY, ActionRule::FIRST_TRIGGER},
    {Action::FRAME_STEP, "frame_step", Context::REPLAY, ActionRule::FIRST_TRIGGER},
    {Action::MARK_FRAME, "mark_frame", Context::REPLAY, ActionRule::FIRST_TRIGGER},
    {Action::REPLAY_SPEED_0, "replay_speed_0", Context::REPLAY, ActionRule::FIRST_TRIGGER},
    {Action::REPLAY_SPEED_1, "replay_speed_1", Context::REPLAY, ActionRule::FIRST_TRIGGER},
    {Action::REPLAY_SPEED_2, "replay_speed_2", Context::REPLAY, ActionRule::FIRST_TRIGGER},
    {Action::REPLAY_SPEED_3, "replay_speed_3", Context::REPLAY, ActionRule::FIRST_TRIGGER},
    {Action::REPLAY_SPEED_4, "replay_speed_4", Context::REPLAY, ActionRule::FIRST_TRIGGER},
    {Action::REPLAY_SPEED_5, "replay_speed_5", Context::REPLAY, ActionRule::FIRST_TRIGGER},
    {Action::REPLAY_SPEED_6, "replay_speed_6", Context::REPLAY, ActionRule::FIRST_TRIGGER},
    {Action::REPLAY_SPEED_7, "replay_speed_7", Context::REPLAY, ActionRule::FIRST_TRIGGER},
    {Action::REPLAY_SPEED_8, "replay_speed_8", Context::REPLAY, ActionRule::FIRST_TRIGGER},
    {Action::REPLAY_SPEED_9, "replay_speed_9", Context::REPLAY, ActionRule::FIRST_TRIGGER},
    {Action::OPEN_CHAT, "open_chat", Context::GAME, ActionRule::FIRST_TRIGGER},
    {Action::TEXT_LEFT, "text_left", Context::CHAT, ActionRule::FIRST_TRIGGER},
    {Action::TEXT_RIGHT, "text_right", Context::CHAT, ActionRule::FIRST_TRIGGER},
    {Action::TEXT_DELETE, "text_delete", Context::CHAT, ActionRule::FIRST_TRIGGER},
    {Action::TEXT_BACKSPACE, "text_backspace", Context::CHAT, ActionRule::FIRST_TRIGGER},
    {Action::TEXT_HOME, "text_home", Context::CHAT, ActionRule::FIRST_TRIGGER},
    {Action::TEXT_END, "text_end", Context::CHAT, ActionRule::FIRST_TRIGGER},
    {Action::TEXT_PASTE, "text_paste", Context::CHAT, ActionRule::FIRST_TRIGGER},
    {Action::TEXT_WORD_LEFT, "text_word_left", Context::CHAT, ActionRule::FIRST_TRIGGER},
    {Action::TEXT_WORD_RIGHT, "text_word_right", Context::CHAT, ActionRule::FIRST_TRIGGER},
    {Action::TEXT_DELETE_WORD, "text_delete_word", Context::CHAT, ActionRule::FIRST_TRIGGER},
    {Action::TEXT_BACKSPACE_WORD, "text_backspace_word", Context::CHAT, ActionRule::FIRST_TRIGGER},
    {Action::CHAT_HISTORY_OPEN, "chat_history_open", Context::CHAT, ActionRule::FIRST_TRIGGER},
    {Action::CHAT_HISTORY_CLOSE, "chat_history_close", Context::CHAT, ActionRule::FIRST_TRIGGER},
    {Action::CHAT_MORE_LINES, "chat_more_lines", Context::CHAT, ActionRule::FIRST_TRIGGER},
    {Action::CHAT_FEWER_LINES, "chat_fewer_lines", Context::CHAT, ActionRule::FIRST_TRIGGER},
    {Action::PAUSE_MENU, "pause_menu", Context::MENU, ActionRule::FIRST_TRIGGER},
    {Action::MINIMIZE, "minimize", Context::MENU, ActionRule::RELEASE_KEYS},
    {Action::UNKNOWN_WA_15, "unknown_wa_15", Context::GAME, ActionRule::FIRST_TRIGGER},
    {Action::UNKNOWN_WA_45, "unknown_wa_45", Context::GAME, ActionRule::FIRST_TRIGGER},
    {Action::UNKNOWN_WA_46, "unknown_wa_46", Context::GAME, ActionRule::FIRST_TRIGGER},
    {Action::UNKNOWN_WA_48, "unknown_wa_48", Context::GAME, ActionRule::FIRST_TRIGGER},
    {Action::UNKNOWN_WA_52, "unknown_wa_52", Context::GAME, ActionRule::FIRST_TRIGGER},
    {Action::CHAT_TARGET_1, "chat_target_1", Context::GAME, ActionRule::FIRST_TRIGGER},
    {Action::CHAT_TARGET_2, "chat_target_2", Context::GAME, ActionRule::FIRST_TRIGGER},
    {Action::CHAT_TARGET_3, "chat_target_3", Context::GAME, ActionRule::FIRST_TRIGGER},
    {Action::CHAT_TARGET_4, "chat_target_4", Context::GAME, ActionRule::FIRST_TRIGGER},
    {Action::CHAT_TARGET_5, "chat_target_5", Context::GAME, ActionRule::FIRST_TRIGGER},
    {Action::CHAT_TARGET_6, "chat_target_6", Context::GAME, ActionRule::FIRST_TRIGGER},
    {Action::CHAT_TARGET_7, "chat_target_7", Context::GAME, ActionRule::FIRST_TRIGGER},
    {Action::CHAT_TARGET_8, "chat_target_8", Context::GAME, ActionRule::FIRST_TRIGGER},
    {Action::CHAT_TARGET_9, "chat_target_9", Context::GAME, ActionRule::FIRST_TRIGGER},
    {Action::CHAT_TARGET_10, "chat_target_10", Context::GAME, ActionRule::FIRST_TRIGGER},
    {Action::CHAT_TARGET_11, "chat_target_11", Context::GAME, ActionRule::FIRST_TRIGGER},
    {Action::CHAT_TARGET_12, "chat_target_12", Context::GAME, ActionRule::FIRST_TRIGGER},
    {Action::CHAT_TARGET_MODIFIER, "chat_target_modifier", Context::GAME, ActionRule::FIRST_TRIGGER},
    {Action::CLOSE_CHAT, "close_chat", Context::GAME, ActionRule::FIRST_TRIGGER},
    {Action::POINTER_PRIMARY, "pointer_primary", Context::POINTER, ActionRule::FIRST_TRIGGER},
    {Action::POINTER_SECONDARY, "pointer_secondary", Context::POINTER, ActionRule::FIRST_TRIGGER},
    {Action::POINTER_TERTIARY, "pointer_tertiary", Context::POINTER, ActionRule::FIRST_TRIGGER},
    {Action::WEAPON_SETTING_NEXT, "weapon_setting_next", Context::MATCH, ActionRule::FIRST_TRIGGER},
    {Action::BOUNCE_TOGGLE, "bounce_toggle", Context::MATCH, ActionRule::FIRST_TRIGGER},
    {Action::MENU_BACK, "menu_back", Context::MENU, ActionRule::FIRST_TRIGGER},
    {Action::PANEL_LEFT, "panel_left", Context::PANEL, ActionRule::FIRST_TRIGGER},
    {Action::PANEL_RIGHT, "panel_right", Context::PANEL, ActionRule::FIRST_TRIGGER},
    {Action::PANEL_UP, "panel_up", Context::PANEL, ActionRule::FIRST_TRIGGER},
    {Action::PANEL_DOWN, "panel_down", Context::PANEL, ActionRule::FIRST_TRIGGER},
    {Action::PANEL_PICK, "panel_pick", Context::PANEL, ActionRule::FIRST_TRIGGER},
    {Action::PANEL_CLOSE, "panel_close", Context::PANEL, ActionRule::FIRST_TRIGGER},
    {Action::ZOOM_IN, "zoom_in", Context::CAMERA, ActionRule::FIRST_TRIGGER},
    {Action::ZOOM_OUT, "zoom_out", Context::CAMERA, ActionRule::FIRST_TRIGGER},
    {Action::MOVE_VIEW, "move_view", Context::CAMERA, ActionRule::FIRST_TRIGGER},
}};
// clang-format on

static_assert(
    [] {
        for (std::size_t index = 0; index < ACTIONS.size(); ++index) {
            if (std::to_underlying(ACTIONS[index].action) != index) {
                return false;
            }
        }

        return true;
    }(),
    "the table lists the actions in their order");

[[nodiscard]] const ActionInfo& info(Action action) { return ACTIONS[std::to_underlying(action)]; }

}  // namespace

std::string_view action_name(Action action) { return info(action).name; }

std::optional<Action> action_named(std::string_view name) {
    for (const ActionInfo& entry : ACTIONS) {
        if (entry.name == name) {
            return entry.action;
        }
    }

    return std::nullopt;
}

Context context_of(Action action) { return info(action).context; }

ActionRule rule_of(Action action) { return info(action).rule; }

}  // namespace wh::controls

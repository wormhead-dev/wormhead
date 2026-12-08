// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/controls/profile/wa_actions.hh>

#include <array>
#include <cstddef>

namespace wh::controls {

namespace {

// The game's actions, number by number.
constexpr std::array<std::optional<Action>, LAST_WA_ACTION + 1> ACTIONS_OF_WA{
    std::nullopt,  // 0
    Action::NEXT_WORM,  // 1
    Action::FIRE,  // 2
    Action::JUMP,  // 3
    Action::JUMP,  // 4
    Action::BACKFLIP,  // 5
    Action::WALK_LEFT,  // 6
    Action::WALK_RIGHT,  // 7
    Action::AIM_UP,  // 8
    Action::AIM_DOWN,  // 9
    Action::AIM_HOLD,  // 10
    Action::LOCK_FACING,  // 11
    Action::POSITION_LOCK,  // 12
    Action::CAMERA_LOCK,  // 13
    Action::CENTRE_CAMERA,  // 14
    Action::UNKNOWN_WA_15,  // 15
    Action::TEXT_LEFT,  // 16
    Action::TEXT_RIGHT,  // 17
    Action::TEXT_DELETE,  // 18
    Action::TEXT_BACKSPACE,  // 19
    Action::TEXT_HOME,  // 20
    Action::TEXT_END,  // 21
    Action::TEXT_PASTE,  // 22
    Action::TEXT_WORD_LEFT,  // 23
    Action::TEXT_WORD_RIGHT,  // 24
    Action::TEXT_DELETE_WORD,  // 25
    Action::TEXT_BACKSPACE_WORD,  // 26
    std::nullopt,  // 27
    std::nullopt,  // 28
    std::nullopt,  // 29
    std::nullopt,  // 30
    Action::DIRECTION_LEFT,  // 31
    Action::DIRECTION_RIGHT,  // 32
    Action::SHAPE_PREVIOUS,  // 33
    Action::SHAPE_NEXT,  // 34
    Action::PAUSE_MENU,  // 35
    std::nullopt,  // 36
    Action::CYCLE_BACKGROUND,  // 37
    Action::CYCLE_WORM_LABELS,  // 38
    Action::TOGGLE_TRANSPARENT_LABELS,  // 39
    Action::TOGGLE_ENERGY_BARS,  // 40
    Action::TOGGLE_PRECISE_CLOCKS,  // 41
    std::nullopt,  // 42
    std::nullopt,  // 43
    std::nullopt,  // 44
    Action::UNKNOWN_WA_45,  // 45
    Action::UNKNOWN_WA_46,  // 46
    Action::INSTANT_REPLAY,  // 47
    Action::UNKNOWN_WA_48,  // 48
    Action::FRAME_STEP,  // 49
    Action::MARK_FRAME,  // 50
    Action::SPEED_MODIFIER,  // 51
    Action::UNKNOWN_WA_52,  // 52
    Action::SKIP_REPLAY,  // 53
    Action::MINIMIZE,  // 54
    Action::WEAPON_SETTING_0,  // 55
    Action::WEAPON_SETTING_1,  // 56
    Action::WEAPON_SETTING_2,  // 57
    Action::WEAPON_SETTING_3,  // 58
    Action::WEAPON_SETTING_4,  // 59
    Action::WEAPON_SETTING_5,  // 60
    Action::WEAPON_SETTING_6,  // 61
    Action::WEAPON_SETTING_7,  // 62
    Action::WEAPON_SETTING_8,  // 63
    Action::WEAPON_SETTING_9,  // 64
    Action::WEAPON_SETTING_10,  // 65
    Action::WEAPON_GROUP_0,  // 66
    Action::WEAPON_GROUP_1,  // 67
    Action::WEAPON_GROUP_2,  // 68
    Action::WEAPON_GROUP_3,  // 69
    Action::WEAPON_GROUP_4,  // 70
    Action::WEAPON_GROUP_5,  // 71
    Action::WEAPON_GROUP_6,  // 72
    Action::WEAPON_GROUP_7,  // 73
    Action::WEAPON_GROUP_8,  // 74
    Action::WEAPON_GROUP_9,  // 75
    Action::WEAPON_GROUP_10,  // 76
    Action::WEAPON_GROUP_11,  // 77
    Action::WEAPON_GROUP_12,  // 78
    Action::BOUNCE_LOW,  // 79
    Action::BOUNCE_HIGH,  // 80
    Action::CHAT_TARGET_1,  // 81
    Action::CHAT_TARGET_2,  // 82
    Action::CHAT_TARGET_3,  // 83
    Action::CHAT_TARGET_4,  // 84
    Action::CHAT_TARGET_5,  // 85
    Action::CHAT_TARGET_6,  // 86
    Action::CHAT_TARGET_7,  // 87
    Action::CHAT_TARGET_8,  // 88
    Action::CHAT_TARGET_9,  // 89
    Action::CHAT_TARGET_10,  // 90
    Action::CHAT_TARGET_11,  // 91
    Action::CHAT_TARGET_12,  // 92
    Action::CHAT_TARGET_MODIFIER,  // 93
    Action::OPEN_CHAT,  // 94
    Action::CLOSE_CHAT,  // 95
    Action::CHAT_HISTORY_OPEN,  // 96
    Action::CHAT_HISTORY_CLOSE,  // 97
    Action::CHAT_MORE_LINES,  // 98
    Action::CHAT_FEWER_LINES,  // 99
    Action::REPLAY_SPEED_0,  // 100
    Action::REPLAY_SPEED_1,  // 101
    Action::REPLAY_SPEED_2,  // 102
    Action::REPLAY_SPEED_3,  // 103
    Action::REPLAY_SPEED_4,  // 104
    Action::REPLAY_SPEED_5,  // 105
    Action::REPLAY_SPEED_6,  // 106
    Action::REPLAY_SPEED_7,  // 107
    Action::REPLAY_SPEED_8,  // 108
    Action::REPLAY_SPEED_9,  // 109
    Action::CAMERA_SCROLL_LOCK,  // 110
    Action::CURSOR_FAST,  // 111
};

}  // namespace

std::optional<Action> action_of_wa(std::int32_t wa_action) {
    if (wa_action < 1 || wa_action > LAST_WA_ACTION) {
        return std::nullopt;
    }

    return ACTIONS_OF_WA[static_cast<std::size_t>(wa_action)];
}

std::optional<std::int32_t> wa_action_of(Action action) {
    // From the top, so JUMP is 4 rather than 3.
    for (std::int32_t wa_action = LAST_WA_ACTION; wa_action >= 1; --wa_action) {
        if (ACTIONS_OF_WA[static_cast<std::size_t>(wa_action)] == action) {
            return wa_action;
        }
    }

    return std::nullopt;
}

}  // namespace wh::controls

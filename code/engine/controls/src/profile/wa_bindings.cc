// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/controls/profile/wa_bindings.hh>

#include <array>
#include <cstddef>
#include <initializer_list>
#include <utility>
#include <vector>

namespace wh::controls {

namespace {

constexpr Modifier UP = Modifier::UP;
constexpr Modifier DOWN = Modifier::DOWN;

// WA.exe's digits run '0'..'9'; the keyboard's from 1 to 0.
constexpr std::array DIGITS{Key::DIGIT_0, Key::DIGIT_1, Key::DIGIT_2, Key::DIGIT_3, Key::DIGIT_4,
                            Key::DIGIT_5, Key::DIGIT_6, Key::DIGIT_7, Key::DIGIT_8, Key::DIGIT_9};
constexpr std::array FUNCTION_KEYS{Key::F1, Key::F2, Key::F3, Key::F4,  Key::F5,  Key::F6,
                                   Key::F7, Key::F8, Key::F9, Key::F10, Key::F11, Key::F12};

[[nodiscard]] Action offset(Action first, std::size_t index) {
    return static_cast<Action>(std::to_underlying(first) + index);
}

}  // namespace

// The game's keys, action by action.
BindingSet wa_bindings(std::int32_t console_key_mode) {
    BindingSet set;
    const auto bind = [&set](std::initializer_list<Action> actions, std::initializer_list<Trigger> triggers) {
        for (const Action action : actions) {
            set.bind(action, std::vector<Trigger>(triggers));
        }
    };
    const std::initializer_list<Trigger> shift{{Key::LEFT_SHIFT}, {Key::RIGHT_SHIFT}};
    const std::initializer_list<Trigger> ctrl{{Key::LEFT_CTRL}, {Key::RIGHT_CTRL}};
    const std::initializer_list<Trigger> alt{{Key::LEFT_ALT}, {Key::RIGHT_ALT}};

    bind({Action::NEXT_WORM}, {{Key::TAB}});                                                  // 1
    bind({Action::FIRE, Action::UNKNOWN_WA_15, Action::SKIP_REPLAY}, {{Key::SPACE}});        // 2, 15, 53
    bind({Action::JUMP}, {{Key::RETURN}, {Key::KP_ENTER}});                                   // 3, 4
    bind({Action::BACKFLIP}, {{Key::BACKSPACE}});                                             // 5
    bind({Action::WALK_LEFT, Action::DIRECTION_LEFT, Action::SHAPE_PREVIOUS}, {{Key::LEFT}});  // 6, 31, 33
    bind({Action::WALK_RIGHT, Action::DIRECTION_RIGHT, Action::SHAPE_NEXT}, {{Key::RIGHT}});   // 7, 32, 34
    bind({Action::AIM_UP}, {{Key::UP}});                                                      // 8
    bind({Action::AIM_DOWN}, {{Key::DOWN}});                                                  // 9
    bind({Action::AIM_HOLD}, {{Key::UP}, {Key::DOWN}});                                       // 10
    bind({Action::LOCK_FACING, Action::SPEED_MODIFIER, Action::CURSOR_FAST}, shift);          // 11, 51, 111
    bind({Action::POSITION_LOCK, Action::UNKNOWN_WA_48}, {{Key::T}});                       // 12, 48
    bind({Action::CAMERA_LOCK, Action::CENTRE_CAMERA, Action::TEXT_HOME}, {{Key::HOME}});     // 13, 14, 20
    bind({Action::TEXT_LEFT}, {{.control = Key::LEFT, .ctrl = UP}});                          // 16
    bind({Action::TEXT_RIGHT}, {{.control = Key::RIGHT, .ctrl = UP}});                        // 17
    bind({Action::TEXT_DELETE}, {{.control = Key::DELETE_FORWARD, .ctrl = UP}});                      // 18
    bind({Action::TEXT_BACKSPACE}, {{.control = Key::BACKSPACE, .ctrl = UP}});                // 19
    bind({Action::TEXT_END}, {{Key::END}});                                                   // 21
    bind({Action::TEXT_PASTE}, {{.control = Key::INSERT, .shift = DOWN, .ctrl = UP, .alt = UP},
                                {.control = Key::V, .shift = UP, .ctrl = DOWN, .alt = UP}});  // 22
    bind({Action::TEXT_WORD_LEFT}, {{.control = Key::LEFT, .ctrl = DOWN}});                   // 23
    bind({Action::TEXT_WORD_RIGHT}, {{.control = Key::RIGHT, .ctrl = DOWN}});                 // 24
    bind({Action::TEXT_DELETE_WORD}, {{.control = Key::DELETE_FORWARD, .ctrl = DOWN}});               // 25
    bind({Action::TEXT_BACKSPACE_WORD}, {{.control = Key::BACKSPACE, .ctrl = DOWN}});         // 26
    bind({Action::PAUSE_MENU}, {{Key::ESCAPE}});                                              // 35
    bind({Action::CYCLE_BACKGROUND}, {{Key::INSERT}});                                        // 37
    bind({Action::CYCLE_WORM_LABELS}, {{.control = Key::DELETE_FORWARD, .shift = UP, .alt = UP}});    // 38
    bind({Action::TOGGLE_TRANSPARENT_LABELS}, {{.control = Key::DELETE_FORWARD, .shift = UP, .alt = DOWN}});  // 39
    bind({Action::TOGGLE_ENERGY_BARS}, {{.control = Key::DELETE_FORWARD, .shift = DOWN, .alt = UP}});  // 40
    bind({Action::TOGGLE_PRECISE_CLOCKS}, {{.control = Key::DELETE_FORWARD, .shift = DOWN, .alt = DOWN}});  // 41
    bind({Action::UNKNOWN_WA_45, Action::UNKNOWN_WA_46, Action::UNKNOWN_WA_52}, alt);   // 45, 46, 52
    bind({Action::INSTANT_REPLAY}, {{Key::R}});                                               // 47
    bind({Action::FRAME_STEP}, {{Key::S}});                                                   // 49
    bind({Action::MARK_FRAME}, {{Key::M}});                                                   // 50
    bind({Action::MINIMIZE}, {{.control = Key::ESCAPE, .shift = DOWN}});                      // 54
    for (std::size_t digit = 0; digit < DIGITS.size(); ++digit) {
        set.bind(offset(Action::WEAPON_SETTING_0, digit), {{DIGITS[digit]}});  // 55..64
        set.bind(offset(Action::REPLAY_SPEED_0, digit), {{DIGITS[digit]}});    // 100..109
    }

    bind({Action::WEAPON_SETTING_10}, {{Key::DIGIT_0}});  // 65
    // 66: either of the console key's lookups that the mode turns on.
    const auto mode = static_cast<std::uint32_t>(console_key_mode);
    if (((mode - 1U) & 1U) != 0 || ((mode + 1U) & 2U) != 0) {
        bind({Action::WEAPON_GROUP_0}, {{Key::GRAVE}});
    }

    for (std::size_t key = 0; key < FUNCTION_KEYS.size(); ++key) {
        set.bind(offset(Action::WEAPON_GROUP_1, key), {{FUNCTION_KEYS[key]}});   // 67..78
        set.bind(offset(Action::CHAT_TARGET_1, key), {{FUNCTION_KEYS[key]}});    // 81..92
    }

    bind({Action::BOUNCE_LOW}, {{Key::MINUS}, {Key::KP_MINUS}});                             // 79
    bind({Action::BOUNCE_HIGH}, {{Key::KP_PLUS}, {Key::EQUALS}});                            // 80
    bind({Action::CHAT_TARGET_MODIFIER}, ctrl);                                                   // 93
    bind({Action::OPEN_CHAT}, {{Key::PAGE_DOWN}});                                            // 94
    bind({Action::CLOSE_CHAT}, {{Key::PAGE_UP}});                                       // 95
    bind({Action::CHAT_HISTORY_OPEN}, {{.control = Key::PAGE_DOWN, .ctrl = DOWN}});           // 96
    bind({Action::CHAT_HISTORY_CLOSE}, {{.control = Key::PAGE_UP, .ctrl = DOWN}});            // 97
    bind({Action::CHAT_MORE_LINES}, {{.control = Key::DOWN, .ctrl = DOWN}});                  // 98
    bind({Action::CHAT_FEWER_LINES}, {{.control = Key::UP, .ctrl = DOWN}});                   // 99
    bind({Action::CAMERA_SCROLL_LOCK}, {{Key::SCROLL_LOCK}});                                // 110
    return set;
}

}  // namespace wh::controls

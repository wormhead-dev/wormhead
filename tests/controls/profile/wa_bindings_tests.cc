// SPDX-License-Identifier: GPL-3.0-or-later
// WA.exe's bindings through the WA edge model, against a model of how the game
// tests a key and its latch in its own key tables. The same comparison was run
// against WA.exe itself.
#include <wh/controls/actions/action_reader.hh>
#include <wh/controls/profile/wa_actions.hh>
#include <wh/controls/profile/wa_bindings.hh>
#include <wh/controls/profile/wa_virtual_keys.hh>

#include <catch2/catch_test_macros.hpp>

#include <array>
#include <cstdint>
#include <optional>
#include <random>
#include <utility>
#include <vector>

using namespace wh::controls;

namespace {

// WA.exe's input state: the down bytes, the latches and the Ctrl+Home lock.
struct WaTables {
    std::array<std::uint8_t, 256> down{};
    std::array<std::uint8_t, 256> latch{};
    bool home_lock = false;
    bool scroll_lock = false;
};

constexpr std::uint8_t VK_SHIFT = 0x10;
constexpr std::uint8_t VK_CONTROL = 0x11;
constexpr std::uint8_t VK_MENU = 0x12;
constexpr std::uint8_t VK_ESCAPE = 0x1B;
constexpr std::uint8_t VK_HOME = 0x24;
constexpr std::uint8_t VK_GRAVE = 0xC0;  // what both console lookups give on a US keyboard

// The game's test of a key and its latch.
bool test(WaTables& tables, std::uint8_t vk, std::int32_t mode) {
    if (mode < 0) {
        return tables.latch[vk] != 0;
    }

    if (tables.latch[vk] != 0) {
        return false;
    }

    if (tables.down[vk] != 0) {
        tables.latch[vk] = static_cast<std::uint8_t>(mode);
    }

    return tables.down[vk] != 0;
}

// How the game resolves an action from its key tables.
bool resolve(WaTables& tables, std::int32_t action, std::int32_t mode, std::int32_t console_mode) {
    const bool shift = tables.down[VK_SHIFT] != 0;
    const bool ctrl = tables.down[VK_CONTROL] != 0;
    const bool alt = tables.down[VK_MENU] != 0;
    const auto key = [&](std::uint8_t vk) { return test(tables, vk, mode); };

    switch (action) {
    case 1:
        return key(0x09);
    case 2:
    case 15:
    case 53:
        return key(0x20);
    case 3:
    case 4:
        return key(0x0D);
    case 5:
        return key(0x08);
    case 6:
    case 31:
    case 33:
        return key(0x25);
    case 7:
    case 32:
    case 34:
        return key(0x27);
    case 8:
        return key(0x26);
    case 9:
        return key(0x28);
    case 10:
        return key(0x26) || key(0x28) || key(0xFF) || key(0x0C);
    case 11:
    case 51:
    case 111:
        return key(VK_SHIFT);
    case 12:
    case 48:
        return key(0x54);
    case 13:
        if (!key(VK_HOME)) {
            return tables.home_lock;
        }

        if (ctrl) {
            tables.latch[VK_HOME] = 2;
            tables.home_lock = true;
            return true;
        }

        tables.home_lock = false;
        return true;
    case 14:
    case 20:
        return key(VK_HOME);
    case 16:
        return !ctrl && key(0x25);
    case 17:
        return !ctrl && key(0x27);
    case 18:
        return !ctrl && key(0x2E);
    case 19:
        return !ctrl && key(0x08);
    case 21:
        return key(0x23);
    case 22:
        if (shift && !ctrl && !alt && key(0x2D)) {
            return true;
        }

        return ctrl && !shift && !alt && key(0x56);
    case 23:
        return ctrl && key(0x25);
    case 24:
        return ctrl && key(0x27);
    case 25:
        return ctrl && key(0x2E);
    case 26:
        return ctrl && key(0x08);
    case 35:
        return key(VK_ESCAPE);
    case 37:
        return key(0x2D);
    case 38:
        return !shift && !alt && key(0x2E);
    case 39:
        return !shift && alt && key(0x2E);
    case 40:
        return shift && !alt && key(0x2E);
    case 41:
        return shift && alt && key(0x2E);
    case 45:
    case 46:
    case 52:
        return key(VK_MENU);
    case 47:
        return key(0x52);
    case 49:
        return key(0x53);
    case 50:
        return key(0x4D);
    case 54:
        if (!shift || !key(VK_ESCAPE)) {
            return false;
        }

        tables.down[VK_SHIFT] = tables.down[VK_ESCAPE] = 0;
        tables.latch[VK_SHIFT] = tables.latch[VK_ESCAPE] = 0;
        return true;
    case 65:
        return key(0x30);
    case 66: {
        bool fired = false;

        if (((static_cast<std::uint32_t>(console_mode) - 1U) & 1U) != 0) {
            fired = key(VK_GRAVE);
        }

        if (((static_cast<std::uint32_t>(console_mode) + 1U) & 2U) != 0) {
            fired = key(VK_GRAVE) || fired;
        }

        return fired;
    }
    case 79:
        return key(0xBD) || key(0x6D);
    case 80:
        return key(0x6B) || key(0xBB);
    case 93:
        return key(VK_CONTROL);
    case 94:
        return key(0x22);
    case 95:
        return key(0x21);
    case 96:
        return ctrl && key(0x22);
    case 97:
        return ctrl && key(0x21);
    case 98:
        return ctrl && key(0x28);
    case 99:
        return ctrl && key(0x26);
    case 110:
        return tables.scroll_lock;
    default:
        break;
    }

    if (action >= 55 && action <= 64) {
        return key(static_cast<std::uint8_t>(action - 7));
    }

    if (action >= 67 && action <= 78) {
        return key(static_cast<std::uint8_t>(action + 0x2D));
    }

    if (action >= 81 && action <= 92) {
        return key(static_cast<std::uint8_t>(action + 0x1F));
    }

    if (action >= 100 && action <= 109) {
        return key(static_cast<std::uint8_t>(action - 0x34));
    }

    return false;
}

// The codes WA.exe's bindings test that a key sends (0xFF and Clear send
// none; wa_bindings.hh).
std::vector<std::uint8_t> bound_codes() {
    std::vector<std::uint8_t> codes{0x08, 0x09, 0x0D, 0x10, 0x11, 0x12, 0x1B, 0x20, 0x21, 0x22,
                                    0x23, 0x24, 0x25, 0x26, 0x27, 0x28, 0x2D, 0x2E, 0x4D, 0x52,
                                    0x53, 0x54, 0x56, 0x6B, 0x6D, 0xBB, 0xBD, 0xC0, 0x91};

    for (std::uint8_t code = 0x30; code <= 0x39; ++code) {
        codes.push_back(code);
    }

    for (std::uint8_t code = 0x70; code <= 0x7B; ++code) {
        codes.push_back(code);
    }

    return codes;
}

void compare(std::int32_t console_mode, std::uint32_t seed) {
    std::mt19937 random(seed);
    const std::vector<std::uint8_t> codes = bound_codes();
    WaTables wa;
    ActionReader reader(EdgeModel::WA, wa_bindings(console_mode));

    for (int round = 0; round < 5000; ++round) {
        // The window's shortcuts off: Alt+F4 is a key like any other here.
        Devices devices;
        devices.set_window({.shortcuts = false});
        wa.down = {};
        wa.latch = {};
        wa.scroll_lock = random() % 2 == 0;
        devices.apply(LockEvent{.key = Key::SCROLL_LOCK, .on = wa.scroll_lock});

        for (const std::uint8_t code : codes) {
            if (random() % 4 != 0) {
                continue;
            }

            const Key key = key_of_wa_virtual_key(code).value();
            devices.apply(KeyEvent{.key = key, .down = true});
            wa.down[code] = 1;
            const auto latch = static_cast<std::uint8_t>(random() % 4 == 0 ? random() % 3 : 0);
            wa.latch[code] = latch;
            devices.set_latch(key, static_cast<Latch>(latch));
        }

        for (int query = 0; query < 4; ++query) {
            const auto number = static_cast<std::int32_t>(random() % 113);
            const std::int32_t mode = static_cast<std::int32_t>(random() % 4) - 1;
            const bool expected = resolve(wa, number, mode, console_mode);
            const std::optional<Action> action = action_of_wa(number);
            const bool answered = action && reader.query(devices, *action, static_cast<Query>(mode));
            // The first code whose tables differ, or 0.
            std::uint8_t differs = 0;

            for (const std::uint8_t code : codes) {
                const Key key = key_of_wa_virtual_key(code).value();
                if (devices.slot_down(key) != (wa.down[code] != 0) ||
                    std::to_underlying(devices.latch(key)) != wa.latch[code]) {
                    differs = code;
                }
            }

            CAPTURE(console_mode, round, number, mode);
            REQUIRE(answered == expected);
            REQUIRE(differs == 0);
            REQUIRE(reader.locked(Action::CAMERA_LOCK) == wa.home_lock);
        }
    }
}

}  // namespace

TEST_CASE("the bindings answer every action as WA.exe's do") { compare(0, 1); }

// One test an option, so that each takes as long as the one above.
TEST_CASE("the console key follows WA.exe's option 1 for its two lookups") { compare(1, 11); }

TEST_CASE("the console key follows WA.exe's option 2 for its two lookups") { compare(2, 12); }

TEST_CASE("the console key follows WA.exe's option 3 for its two lookups") { compare(3, 13); }

TEST_CASE("the console key follows WA.exe's option -1 for its two lookups") { compare(-1, 9); }

TEST_CASE("WA.exe's option 3 or 7 for the console key unbinds it, and 1 keeps it") {
    CHECK(wa_bindings(3).triggers(Action::WEAPON_GROUP_0).empty());
    CHECK(wa_bindings(7).triggers(Action::WEAPON_GROUP_0).empty());
    CHECK(wa_bindings(1).triggers(Action::WEAPON_GROUP_0).size() == 1);
}

TEST_CASE("WA.exe's bindings name the keys its switch tests") {
    const BindingSet set = wa_bindings();
    CHECK(set.triggers(Action::JUMP)[0].control == Control(Key::RETURN));
    CHECK(set.triggers(Action::WEAPON_SETTING_0)[0].control == Control(Key::DIGIT_0));
    CHECK(set.triggers(Action::WEAPON_SETTING_1)[0].control == Control(Key::DIGIT_1));
    CHECK(set.triggers(Action::REPLAY_SPEED_9)[0].control == Control(Key::DIGIT_9));
    CHECK(set.triggers(Action::WEAPON_GROUP_1)[0].control == Control(Key::F1));
    CHECK(set.triggers(Action::CHAT_TARGET_12)[0].control == Control(Key::F12));
    CHECK(set.triggers(Action::WEAPON_GROUP_0)[0].control == Control(Key::GRAVE));
}

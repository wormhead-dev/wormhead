// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/controls/profile/wa_virtual_keys.hh>

#include <cstddef>

namespace wh::controls {

namespace {

[[nodiscard]] constexpr std::optional<std::uint8_t> code(std::uint8_t value) { return value; }

}  // namespace

std::optional<std::uint8_t> wa_virtual_key(Key key) {
    switch (key) {
    case Key::A:
        return code(0x41);
    case Key::B:
        return code(0x42);
    case Key::C:
        return code(0x43);
    case Key::D:
        return code(0x44);
    case Key::E:
        return code(0x45);
    case Key::F:
        return code(0x46);
    case Key::G:
        return code(0x47);
    case Key::H:
        return code(0x48);
    case Key::I:
        return code(0x49);
    case Key::J:
        return code(0x4A);
    case Key::K:
        return code(0x4B);
    case Key::L:
        return code(0x4C);
    case Key::M:
        return code(0x4D);
    case Key::N:
        return code(0x4E);
    case Key::O:
        return code(0x4F);
    case Key::P:
        return code(0x50);
    case Key::Q:
        return code(0x51);
    case Key::R:
        return code(0x52);
    case Key::S:
        return code(0x53);
    case Key::T:
        return code(0x54);
    case Key::U:
        return code(0x55);
    case Key::V:
        return code(0x56);
    case Key::W:
        return code(0x57);
    case Key::X:
        return code(0x58);
    case Key::Y:
        return code(0x59);
    case Key::Z:
        return code(0x5A);
    case Key::DIGIT_1:
        return code(0x31);
    case Key::DIGIT_2:
        return code(0x32);
    case Key::DIGIT_3:
        return code(0x33);
    case Key::DIGIT_4:
        return code(0x34);
    case Key::DIGIT_5:
        return code(0x35);
    case Key::DIGIT_6:
        return code(0x36);
    case Key::DIGIT_7:
        return code(0x37);
    case Key::DIGIT_8:
        return code(0x38);
    case Key::DIGIT_9:
        return code(0x39);
    case Key::DIGIT_0:
        return code(0x30);
    case Key::RETURN:
    case Key::KP_ENTER:
        return code(0x0D);
    case Key::ESCAPE:
        return code(0x1B);
    case Key::BACKSPACE:
        return code(0x08);
    case Key::TAB:
        return code(0x09);
    case Key::SPACE:
        return code(0x20);
    case Key::MINUS:
        return code(0xBD);
    case Key::EQUALS:
        return code(0xBB);
    case Key::LEFT_BRACKET:
        return code(0xDB);
    case Key::RIGHT_BRACKET:
        return code(0xDD);
    case Key::BACKSLASH:
        return code(0xDC);
    case Key::SEMICOLON:
        return code(0xBA);
    case Key::APOSTROPHE:
        return code(0xDE);
    case Key::GRAVE:
        return code(0xC0);
    case Key::COMMA:
        return code(0xBC);
    case Key::PERIOD:
        return code(0xBE);
    case Key::SLASH:
        return code(0xBF);
    case Key::CAPS_LOCK:
        return code(0x14);
    case Key::F1:
        return code(0x70);
    case Key::F2:
        return code(0x71);
    case Key::F3:
        return code(0x72);
    case Key::F4:
        return code(0x73);
    case Key::F5:
        return code(0x74);
    case Key::F6:
        return code(0x75);
    case Key::F7:
        return code(0x76);
    case Key::F8:
        return code(0x77);
    case Key::F9:
        return code(0x78);
    case Key::F10:
        return code(0x79);
    case Key::F11:
        return code(0x7A);
    case Key::F12:
        return code(0x7B);
    case Key::PRINT_SCREEN:
        return code(0x2C);
    case Key::SCROLL_LOCK:
        return code(0x91);
    case Key::PAUSE:
        return code(0x13);
    case Key::INSERT:
        return code(0x2D);
    case Key::HOME:
        return code(0x24);
    case Key::PAGE_UP:
        return code(0x21);
    case Key::DELETE_FORWARD:
        return code(0x2E);
    case Key::END:
        return code(0x23);
    case Key::PAGE_DOWN:
        return code(0x22);
    case Key::RIGHT:
        return code(0x27);
    case Key::LEFT:
        return code(0x25);
    case Key::DOWN:
        return code(0x28);
    case Key::UP:
        return code(0x26);
    case Key::NUM_LOCK:
        return code(0x90);
    case Key::KP_DIVIDE:
        return code(0x6F);
    case Key::KP_MULTIPLY:
        return code(0x6A);
    case Key::KP_MINUS:
        return code(0x6D);
    case Key::KP_PLUS:
        return code(0x6B);
    case Key::KP_1:
        return code(0x61);
    case Key::KP_2:
        return code(0x62);
    case Key::KP_3:
        return code(0x63);
    case Key::KP_4:
        return code(0x64);
    case Key::KP_5:
        return code(0x65);
    case Key::KP_6:
        return code(0x66);
    case Key::KP_7:
        return code(0x67);
    case Key::KP_8:
        return code(0x68);
    case Key::KP_9:
        return code(0x69);
    case Key::KP_0:
        return code(0x60);
    case Key::KP_PERIOD:
        return code(0x6E);
    case Key::NON_US_BACKSLASH:
        return code(0xE2);
    case Key::APPLICATION:
        return code(0x5D);
    case Key::LEFT_CTRL:
    case Key::RIGHT_CTRL:
        return code(0x11);
    case Key::LEFT_SHIFT:
    case Key::RIGHT_SHIFT:
        return code(0x10);
    case Key::LEFT_ALT:
    case Key::RIGHT_ALT:
        return code(0x12);
    case Key::LEFT_GUI:
        return code(0x5B);
    case Key::RIGHT_GUI:
        return code(0x5C);
    default:
        return std::nullopt;
    }
}

std::optional<Key> key_of_wa_virtual_key(std::uint8_t code) {
    // Keys in their order, so a pair's left key and Return come first.
    for (std::size_t value = 0; value < KEY_COUNT; ++value) {
        const auto key = static_cast<Key>(value);
        if (wa_virtual_key(key) == code) {
            return key;
        }
    }

    return std::nullopt;
}

}  // namespace wh::controls

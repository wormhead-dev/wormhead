// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/controls/profile/wa_virtual_keys.hh>

#include <catch2/catch_test_macros.hpp>

#include <cstddef>
#include <cstdint>

using namespace wh::controls;

TEST_CASE("keys send the codes WA.exe's tables are indexed by") {
    CHECK(wa_virtual_key(Key::A) == 0x41);
    CHECK(wa_virtual_key(Key::DIGIT_0) == 0x30);
    CHECK(wa_virtual_key(Key::DIGIT_9) == 0x39);
    CHECK(wa_virtual_key(Key::F1) == 0x70);
    CHECK(wa_virtual_key(Key::F12) == 0x7B);
    CHECK(wa_virtual_key(Key::GRAVE) == 0xC0);
    CHECK(wa_virtual_key(Key::MINUS) == 0xBD);
    CHECK(wa_virtual_key(Key::EQUALS) == 0xBB);
    CHECK(wa_virtual_key(Key::KP_MINUS) == 0x6D);
    CHECK(wa_virtual_key(Key::KP_PLUS) == 0x6B);
    CHECK(wa_virtual_key(Key::KP_0) == 0x60);
    CHECK(wa_virtual_key(Key::KP_9) == 0x69);
    CHECK(wa_virtual_key(Key::SCROLL_LOCK) == 0x91);
    CHECK(wa_virtual_key(Key::PAGE_UP) == 0x21);
    CHECK(wa_virtual_key(Key::PAGE_DOWN) == 0x22);
}

TEST_CASE("pairs send one code, the left key's, and the keypad's Enter sends Return's") {
    CHECK(wa_virtual_key(Key::LEFT_SHIFT) == 0x10);
    CHECK(wa_virtual_key(Key::RIGHT_SHIFT) == 0x10);
    CHECK(wa_virtual_key(Key::RIGHT_CTRL) == 0x11);
    CHECK(wa_virtual_key(Key::RIGHT_ALT) == 0x12);
    CHECK(wa_virtual_key(Key::KP_ENTER) == 0x0D);
    CHECK(key_of_wa_virtual_key(0x10) == Key::LEFT_SHIFT);
    CHECK(key_of_wa_virtual_key(0x11) == Key::LEFT_CTRL);
    CHECK(key_of_wa_virtual_key(0x12) == Key::LEFT_ALT);
    CHECK(key_of_wa_virtual_key(0x0D) == Key::RETURN);
}

TEST_CASE("a key without a code, and a code without a key, have nothing") {
    CHECK_FALSE(wa_virtual_key(Key::NONE).has_value());
    CHECK_FALSE(wa_virtual_key(Key::NON_US_HASH).has_value());
    CHECK_FALSE(wa_virtual_key(static_cast<Key>(0xE8)).has_value());
    CHECK_FALSE(key_of_wa_virtual_key(0xFF).has_value());
    CHECK_FALSE(key_of_wa_virtual_key(0x0C).has_value());
}

TEST_CASE("every code a key sends leads back to a key that sends it") {
    for (std::size_t value = 0; value < KEY_COUNT; ++value) {
        const auto code = wa_virtual_key(static_cast<Key>(value));
        if (!code) {
            continue;
        }

        const auto key = key_of_wa_virtual_key(*code);
        REQUIRE(key.has_value());
        CHECK(wa_virtual_key(key.value()) == code);
    }
}

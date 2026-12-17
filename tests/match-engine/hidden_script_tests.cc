// SPDX-License-Identifier: GPL-3.0-or-later
// A hidden move's script as its reveal carries it (hidden_script.h): its
// bytes there and back, bytes that hold no script, and the digest a machine
// commits to.
#include <wh/match_engine/hidden_script.hh>
#include <wh/protocol/sha256.hh>
#include <wh/sim/command.hh>

#include <catch2/catch_test_macros.hpp>

#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

using namespace wh::match_engine;
namespace sim = wh::sim;

namespace {

// A script of three steps, the second with two commands: a key, and a fire
// whose payload's second word is cut to two bytes by its size.
HiddenScript script() {
    return {{},
            {{.id = sim::MessageId::WALK_LEFT, .payload = {1}, .size = 4},
             {.id = sim::MessageId::FIRE, .payload = {2, 0x01020304}, .size = 6}},
            {}};
}

}  // namespace

TEST_CASE("a hidden move's script goes to bytes and back, each payload the words its bytes fill", "[hidden script]") {
    const std::vector<std::uint8_t> bytes = script_bytes(script());
    const std::vector<std::uint8_t> expected{3,  0, 0, 0,                         // three steps
                                             0,  0,                               // none in the first
                                             2,  0,                               // two in the second
                                             30, 0, 0, 0, 4, 0, 0, 0, 1, 0, 0, 0,  // the key
                                             38, 0, 0, 0, 6, 0, 0, 0, 2, 0, 0, 0, 4, 3,  // the fire
                                             0,  0};                              // none in the third
    CHECK(bytes == expected);
    const HiddenScript back{{},
                            {{.id = sim::MessageId::WALK_LEFT, .payload = {1}, .size = 4},
                             {.id = sim::MessageId::FIRE, .payload = {2, 0x0304}, .size = 6}},
                            {}};
    CHECK(script_of(bytes) == back);
    CHECK(script_of(script_bytes(back)) == back);

    // A payload shorter than its size gives zeros; a size below 0 gives none.
    const HiddenScript odd{{{.id = sim::MessageId::FIRE, .payload = {}, .size = 3},
                            {.id = sim::MessageId::FIRE, .payload = {7}, .size = -1}}};
    const HiddenScript even{{{.id = sim::MessageId::FIRE, .payload = {0}, .size = 3},
                             {.id = sim::MessageId::FIRE, .payload = {}, .size = 0}}};
    CHECK(script_of(script_bytes(odd)) == even);
    CHECK(script_of(script_bytes({})) == HiddenScript{});
}

TEST_CASE("bytes cut short, with bytes after them, or of a size beyond them hold no script", "[hidden script]") {
    const std::vector<std::uint8_t> bytes = script_bytes(script());

    for (std::size_t length = 0; length < bytes.size(); ++length) {
        CAPTURE(length);
        CHECK_FALSE(script_of(std::span(bytes).first(length)).has_value());
    }

    std::vector<std::uint8_t> longer = bytes;
    longer.push_back(0);
    CHECK_FALSE(script_of(longer).has_value());
    // One step of one command whose size is past every byte.
    const std::vector<std::uint8_t> beyond{1, 0, 0, 0, 1, 0, 30, 0, 0, 0, 0xFF, 0xFF, 0xFF, 0xFF, 1};
    CHECK_FALSE(script_of(beyond).has_value());
}

TEST_CASE("the digest a hidden move's commit holds is of the move, the player, the salt and the script",
          "[hidden script]") {
    const std::vector<std::uint8_t> bytes = script_bytes(script());
    HiddenSalt salt{};
    salt.at(0) = 9;
    std::vector<std::uint8_t> committed{100, 0, 0, 0, 1};
    committed.insert(committed.end(), salt.begin(), salt.end());
    committed.insert(committed.end(), bytes.begin(), bytes.end());
    const wh::protocol::Sha256 digest = script_digest(100, 1, salt, bytes);
    CHECK(digest == wh::protocol::sha256(committed));

    HiddenSalt other_salt = salt;
    other_salt.at(15) = 1;
    std::vector<std::uint8_t> other_bytes = bytes;
    other_bytes.back() = 1;
    CHECK(script_digest(101, 1, salt, bytes) != digest);
    CHECK(script_digest(100, 2, salt, bytes) != digest);
    CHECK(script_digest(100, 1, other_salt, bytes) != digest);
    CHECK(script_digest(100, 1, salt, other_bytes) != digest);
}

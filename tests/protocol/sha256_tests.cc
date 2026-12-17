// SPDX-License-Identifier: GPL-3.0-or-later
// wh::protocol::sha256: the standard's examples (FIPS 180-2 appendix B) and
// messages whose padding fills one block, spills into a second, or follows
// whole blocks.
#include <wh/protocol/sha256.hh>

#include <catch2/catch_test_macros.hpp>

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace {

std::string hex(const wh::protocol::Sha256& digest) {
    constexpr std::string_view DIGITS = "0123456789abcdef";
    std::string text;

    for (const std::uint8_t byte : digest) {
        text += DIGITS[static_cast<std::size_t>(byte >> 4)];
        text += DIGITS[static_cast<std::size_t>(byte & 0xF)];
    }

    return text;
}

std::string digest_of(std::string_view message) {
    std::vector<std::uint8_t> bytes;
    bytes.reserve(message.size());

    for (const char letter : message) {
        bytes.push_back(static_cast<std::uint8_t>(letter));
    }

    return hex(wh::protocol::sha256(bytes));
}

}  // namespace

TEST_CASE("SHA-256 of the standard's examples", "[sha256]") {
    CHECK(digest_of("abc") == "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");
    CHECK(digest_of("abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq") ==
          "248d6a61d20638b8e5c026930c3e6039a33ce45964ff2167f6ecedd419db06c1");
    CHECK(digest_of(std::string(1'000'000, 'a')) == "cdc76e5c9914fb9281a1c7e284d73e67f1809a48a497200e046d39ccc7112cd0");
}

TEST_CASE("SHA-256 pads to one block or two, after whole blocks or none", "[sha256]") {
    for (const auto& [length, digest] : {std::pair<std::size_t, std::string_view>{
                                             0U, "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855"},
                                         {55U, "9f4390f8d30c2dd92ec9f095b65e2b9ae9b0a925a5258e241c9f1e910f734318"},
                                         {64U, "ffe054fe7ae0cb6dc65c3af9b61d5209f439851db43d0ba5997337df154668eb"}}) {
        CAPTURE(length);
        CHECK(digest_of(std::string(length, 'a')) == digest);
    }
}

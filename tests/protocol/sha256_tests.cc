// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/protocol/sha256.hh>

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstdint>
#include <format>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace sha256 = wh::protocol::sha256;

namespace {

std::vector<std::uint8_t> bytes_of(std::string_view text) {
    std::vector<std::uint8_t> out;
    out.reserve(text.size());
    for (const char ch : text) {
        out.push_back(static_cast<std::uint8_t>(ch));
    }

    return out;
}

std::string hex_of(const sha256::Digest& digest) {
    std::string out;
    out.reserve(digest.size() * 2);
    for (const std::uint8_t byte : digest) {
        out += std::format("{:02x}", byte);
    }

    return out;
}

}  // namespace

TEST_CASE("sha256 matches FIPS 180-4 test vectors", "[sha256]") {
    CHECK(hex_of(sha256::digest(bytes_of(""))) == "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855");
    CHECK(hex_of(sha256::digest(bytes_of("abc"))) ==
          "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");
    // 55 bytes is the largest message whose padding fits in one block.
    CHECK(hex_of(sha256::digest(bytes_of(std::string(55, 'a')))) ==
          "9f4390f8d30c2dd92ec9f095b65e2b9ae9b0a925a5258e241c9f1e910f734318");
    // 56 bytes forces the padding length field into a second compression block.
    CHECK(hex_of(sha256::digest(bytes_of("abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq"))) ==
          "248d6a61d20638b8e5c026930c3e6039a33ce45964ff2167f6ecedd419db06c1");
    // 63 bytes leaves only the 0x80 padding byte in the first block.
    CHECK(hex_of(sha256::digest(bytes_of(std::string(63, 'a')))) ==
          "7d3e74a05d7db15bce4ad9ec0658ea98e3f06eeecf16b4c6fff2da457ddc2f34");
    // 64 bytes hits an exact block boundary before padding.
    CHECK(hex_of(sha256::digest(bytes_of("abcdefghbcdefghicdefghijdefghijkefghijklfghijklmghijklmnhijklmno"))) ==
          "2ff100b36c386c65a1afc462ad53e25479bec9498ed00aa5a04de584bc25301b");
    // 112 bytes spans multiple blocks (FIPS 180-4 multi-block vector).
    CHECK(hex_of(sha256::digest(bytes_of(
              "abcdefghbcdefghicdefghijdefghijkefghijklfghijklmghijklmnhijklmnoijklmnopjklmnopqklmnopqrlmnopqrsmnopqrst"
              "nopqrstu"))) == "cf5b16a778af8380036ce59e7b0492370b249b11e8f07a51afac45037afee9d1");

    const std::string million_a(1000000, 'a');
    CHECK(hex_of(sha256::digest(bytes_of(million_a))) ==
          "cdc76e5c9914fb9281a1c7e284d73e67f1809a48a497200e046d39ccc7112cd0");
}

TEST_CASE("sha256 incremental updates agree across chunk sizes", "[sha256]") {
    const std::vector<std::uint8_t> data =
        bytes_of("abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq-extra-bytes-to-cross-blocks");
    const sha256::Digest whole = sha256::digest(data);

    for (const std::size_t chunk : {std::size_t{1}, std::size_t{7}, std::size_t{31}, std::size_t{64}}) {
        sha256::Hasher hasher;
        for (std::size_t offset = 0; offset < data.size(); offset += chunk) {
            hasher.update(std::span(data).subspan(offset, std::min(chunk, data.size() - offset)));
        }

        CHECK(sha256::constant_time_equal(hasher.finish(), whole));
    }

    sha256::Digest altered = whole;
    altered[31] ^= 0x01U;
    CHECK_FALSE(sha256::constant_time_equal(whole, altered));
}

// SPDX-License-Identifier: GPL-3.0-or-later
// wh::protocol::sha256 -- FIPS 180-4 SHA-256 digest helper for WORMHEAD's own
// protocols (such as Battle Royale's commit-reveal round exchange).
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>

namespace wh::protocol::sha256 {

inline constexpr std::size_t DIGEST_SIZE = 32;
inline constexpr std::size_t BLOCK_SIZE = 64;

using Digest = std::array<std::uint8_t, DIGEST_SIZE>;

class Hasher {
public:
    Hasher() = default;

    void update(std::span<const std::uint8_t> data);
    [[nodiscard]] Digest finish();

private:
    void compress(std::span<const std::uint8_t, BLOCK_SIZE> block);

    std::array<std::uint32_t, 8> state_{
        0x6A09E667U, 0xBB67AE85U, 0x3C6EF372U, 0xA54FF53AU, 0x510E527FU, 0x9B05688CU, 0x1F83D9ABU, 0x5BE0CD19U,
    };
    std::array<std::uint8_t, BLOCK_SIZE> buffer_{};
    std::size_t buffered_ = 0;
    std::uint64_t total_bytes_ = 0;
};

[[nodiscard]] Digest digest(std::span<const std::uint8_t> data);

// Compares two digests without returning early on the first differing byte.
[[nodiscard]] bool constant_time_equal(const Digest& left, const Digest& right);

}  // namespace wh::protocol::sha256

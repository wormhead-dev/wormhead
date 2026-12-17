// SPDX-License-Identifier: GPL-3.0-or-later
// wh::protocol::sha256 -- SHA-256 (FIPS 180-4), written from the standard:
// the digest WORMHEAD's hidden move commits a machine's script with before
// any script is shown (docs/design/realtime.md BR3d). WA.exe has none.
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>

namespace wh::protocol {

inline constexpr std::size_t SHA256_BYTES = 32;

using Sha256 = std::array<std::uint8_t, SHA256_BYTES>;

// The digest of `bytes`.
[[nodiscard]] Sha256 sha256(std::span<const std::uint8_t> bytes);

}  // namespace wh::protocol

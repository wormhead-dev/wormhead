// SPDX-License-Identifier: GPL-3.0-or-later
// wh::match_engine -- a hidden move's script as its commit and reveal carry it
// (network.h, HiddenMove; docs/plans/realtime.md BR3d): the script's bytes,
// and the digest a machine commits to before any machine's script is shown.
#pragma once

#include <wh/match_engine/network.hh>
#include <wh/protocol/sha256.hh>

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <vector>

namespace wh::match_engine {

// The salt a machine draws for its commit, which its reveal shows.
inline constexpr std::size_t HIDDEN_SALT_BYTES = 16;

using HiddenSalt = std::array<std::uint8_t, HIDDEN_SALT_BYTES>;

// The script's bytes, little-endian: its step count (4 bytes), then each
// step's command count (2), and each command's id (4), its payload's byte
// count (4) and those bytes of its payload's words.
[[nodiscard]] std::vector<std::uint8_t> script_bytes(const HiddenScript& script);

// The script the bytes hold, each command's payload the words its bytes
// fill; none for bytes cut short or with bytes left over.
[[nodiscard]] std::optional<HiddenScript> script_of(std::span<const std::uint8_t> bytes);

// What a machine commits to: SHA-256 of the move's frame (4 bytes), its
// player's slot (1), its salt and its script's bytes.
[[nodiscard]] protocol::Sha256 script_digest(std::uint32_t turn, std::uint8_t player, const HiddenSalt& salt,
                                             std::span<const std::uint8_t> script);

}  // namespace wh::match_engine

// SPDX-License-Identifier: GPL-3.0-or-later
// The game's language tables (language_data.cc), private to wh-assets.
#pragma once

#include <cstdint>
#include <span>
#include <string_view>

namespace wh::assets::language_data {

// The key of every string id.
[[nodiscard]] std::span<const std::string_view, 0x838> keys();
// The ids ordered by their keys' bytes.
[[nodiscard]] std::span<const std::uint16_t, 0x838> sorted_ids();
// The UTF-8 decoder's class of each byte.
[[nodiscard]] std::span<const std::uint8_t, 256> utf8_classes();
// Its next state, 16 classes per state.
[[nodiscard]] std::span<const std::uint8_t, 144> utf8_transitions();
// The code-page-1251 table: the internal byte of U+0410..U+044F.
[[nodiscard]] std::span<const std::uint8_t, 64> cyrillic();
// The internal byte of U+011E..U+0171.
[[nodiscard]] std::span<const std::uint8_t, 84> special_letters();

}  // namespace wh::assets::language_data

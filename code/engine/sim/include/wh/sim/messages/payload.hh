// SPDX-License-Identifier: GPL-3.0-or-later
// A message's payload as named words. A payload is at most 1032 bytes, and a
// message fills its first words; a struct laid out as those words, with no
// padding, is them, and std::bit_cast turns one into the other, as the
// stream blocks do (checksum/stream_block.hh). Handlers read words through
// decode() and senders build them with encode(): nothing reads a word by its
// index.
#pragma once

#include <wh/sim/messages/message.hh>

#include <algorithm>
#include <array>
#include <bit>
#include <concepts>
#include <cstddef>
#include <cstdint>
#include <type_traits>

namespace wh::sim {

static_assert(std::endian::native == std::endian::little, "a payload word's 16-bit halves are WA.exe's");

// A message's words: 258 of them, of which the sender fills the first few.
// The game leaves the rest unset; wh-sim zero-fills it, and no handler reads
// past the words its senders fill.
using Payload = std::array<std::int32_t, 258>;
inline constexpr std::int32_t PAYLOAD_SIZE = static_cast<std::int32_t>(sizeof(Payload));

// A struct laid out as a payload's first words, in the game's order from word
// 0: std::int32_t, std::uint32_t, math::Fixed, or two std::int16_t halves
// where the game uses halves. Never bool or a byte: a word may hold any bit
// pattern.
template <typename T>
concept WordLayout = !std::is_empty_v<T> && std::is_trivially_copyable_v<T> && std::is_standard_layout_v<T> &&
                     std::has_unique_object_representations_v<T> && sizeof(T) % sizeof(std::int32_t) == 0 &&
                     sizeof(T) <= sizeof(Payload);

// What wh-sim sends: the id a message goes out with, and its words or none.
template <typename T>
concept MessageType = (WordLayout<T> || std::is_empty_v<T>) && requires {
    { T::ID } -> std::convertible_to<MessageId>;
};

template <WordLayout T>
inline constexpr std::size_t WORDS_IN = sizeof(T) / sizeof(std::int32_t);

// The payload read as T. A word past the payload's end reads 0: a command
// carries only its own words, a message without words none. The byte count is
// not consulted; no handler reads it.
template <WordLayout T>
[[nodiscard]] constexpr T decode(const Message& message) {
    std::array<std::int32_t, WORDS_IN<T>> words{};
    const std::size_t given = std::min(message.payload.size(), words.size());
    std::ranges::copy(message.payload.first(given), words.begin());
    return std::bit_cast<T>(words);
}

// T at the start of a whole buffer, zeros after it.
template <WordLayout T>
[[nodiscard]] constexpr Payload encode(const T& words) {
    Payload payload{};
    std::ranges::copy(std::bit_cast<std::array<std::int32_t, WORDS_IN<T>>>(words), payload.begin());
    return payload;
}

// A message without words: the whole buffer, zeros. Not constexpr: a call
// that reads nothing could be folded away at compile time, and the coverage
// gate would never see it run.
template <MessageType T>
    requires std::is_empty_v<T>
[[nodiscard]] Payload encode(const T&) {
    return {};
}

}  // namespace wh::sim

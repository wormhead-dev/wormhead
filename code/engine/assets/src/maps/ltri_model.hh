// SPDX-License-Identifier: GPL-3.0-or-later
// What reading and writing 1-bit "LTRI" pictures share: the arithmetic
// coder's numbers, the rows' modes and runs, and the adaptive models.
#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

namespace wh::assets::ltri {

inline constexpr std::uint32_t LTRI_MAGIC = 0x4952544C;  // "LTRI"

// The coder's registers: 17 bits, the top exclusive.
inline constexpr std::uint32_t TOP_VALUE = 0x20000;
inline constexpr std::uint32_t HALF = 0x10000;
inline constexpr std::uint32_t FIRST_QUARTER = 0x8000;
inline constexpr std::uint32_t THIRD_QUARTER = 0x18000;
inline constexpr std::uint32_t MAX_FREQUENCY = 0x7FFE;

// The rows' modes and runs.
inline constexpr std::size_t MODE_SYMBOLS = 9;
inline constexpr std::size_t MODE_CONTEXTS = MODE_SYMBOLS * MODE_SYMBOLS;
inline constexpr std::uint32_t FIRST_MODE = 4;
inline constexpr std::size_t RUN_SYMBOLS = 104;
inline constexpr std::uint32_t LAST_TERMINATING_RUN = 0x3F;
inline constexpr std::int32_t MAKEUP_STEP = 0x40;
inline constexpr std::uint32_t PASS_MODE = 8;
inline constexpr std::int32_t VERTICAL_CENTRE = 4;  // mode 4 is a change right below the row above's

// An adaptive frequency model: symbols ordered by frequency,
// cumulative counts from the most frequent down.
class Model {
public:
    explicit Model(std::size_t symbols)
        : symbols_(symbols)
        , char_to_index_(symbols)
        , index_to_char_(symbols + 1)
        , frequency_(symbols + 1)
        , cumulative_(symbols + 1) {
        for (std::size_t index = symbols; index > 0; --index) {
            char_to_index_[index - 1] = static_cast<std::uint32_t>(index);
            index_to_char_[index] = static_cast<std::uint32_t>(index - 1);
            frequency_[index] = 1;
            cumulative_[index - 1] = frequency_[index] + cumulative_[index];
        }
    }

    [[nodiscard]] std::size_t symbols() const { return symbols_; }

    [[nodiscard]] std::uint32_t cumulative(std::size_t index) const { return cumulative_[index]; }

    [[nodiscard]] std::uint32_t symbol_at(std::size_t index) const { return index_to_char_[index]; }

    [[nodiscard]] std::size_t index_of(std::uint32_t symbol) const { return char_to_index_[symbol]; }

    // Halves the counts past the limit, moves the symbol ahead of
    // those as frequent as it, and counts it.
    void update(std::size_t index) {
        if (cumulative_[0] > MAX_FREQUENCY) {
            std::uint32_t total = 0;

            for (std::size_t at = symbols_; at > 0; --at) {
                cumulative_[at] = total;
                frequency_[at] = (frequency_[at] + 1) >> 1;
                total += frequency_[at];
            }

            cumulative_[0] = total;
        }

        std::size_t moved = index;
        while (frequency_[moved] == frequency_[moved - 1]) {
            --moved;
        }

        if (moved < index) {
            const std::uint32_t at_moved = index_to_char_[moved];
            const std::uint32_t at_index = index_to_char_[index];
            index_to_char_[moved] = at_index;
            index_to_char_[index] = at_moved;
            char_to_index_[at_moved] = static_cast<std::uint32_t>(index);
            char_to_index_[at_index] = static_cast<std::uint32_t>(moved);
        }

        ++frequency_[moved];

        for (std::size_t at = moved; at > 0; --at) {
            ++cumulative_[at - 1];
        }
    }

private:
    std::size_t symbols_;
    std::vector<std::uint32_t> char_to_index_;
    std::vector<std::uint32_t> index_to_char_;
    std::vector<std::uint32_t> frequency_;
    std::vector<std::uint32_t> cumulative_;
};

}  // namespace wh::assets::ltri

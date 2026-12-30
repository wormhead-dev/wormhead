// SPDX-License-Identifier: GPL-3.0-or-later
// An LTRI 1-bit encoder for the tests: the decoder's models and
// arithmetic coder run the other way (ltri_picture.hh), so a test can write
// any mode and run it wants the decoder to meet.
#pragma once

#include <wh/assets/maps/ltri_picture.hh>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace wh::assets::test {

namespace ltri_detail {

inline constexpr std::uint32_t HALF = 0x10000;
inline constexpr std::uint32_t FIRST_QUARTER = 0x8000;
inline constexpr std::uint32_t THIRD_QUARTER = 0x18000;

// The decoder's model, kept the same way here so the encoder codes what the
// decoder expects.
class Model {
public:
    explicit Model(std::size_t symbols)
        : symbols_(symbols)
        , char_to_index_(symbols)
        , index_to_char_(symbols + 1)
        , frequency_(symbols + 1)
        , cumulative_(symbols + 1) {
        for (std::size_t index = symbols; index > 0; --index) {
            char_to_index_[index - 1] = index;
            index_to_char_[index] = index - 1;
            frequency_[index] = 1;
            cumulative_[index - 1] = frequency_[index] + cumulative_[index];
        }
    }

    [[nodiscard]] std::size_t index_of(std::size_t symbol) const { return char_to_index_.at(symbol); }

    [[nodiscard]] std::uint32_t cumulative(std::size_t index) const { return cumulative_[index]; }

    void update(std::size_t index) {
        if (cumulative_[0] > 0x7FFE) {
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
            const std::size_t at_moved = index_to_char_[moved];
            const std::size_t at_index = index_to_char_[index];
            index_to_char_[moved] = at_index;
            index_to_char_[index] = at_moved;
            char_to_index_[at_moved] = index;
            char_to_index_[at_index] = moved;
        }

        ++frequency_[moved];

        for (std::size_t at = moved; at > 0; --at) {
            ++cumulative_[at - 1];
        }
    }

private:
    std::size_t symbols_;
    std::vector<std::size_t> char_to_index_;
    std::vector<std::size_t> index_to_char_;
    std::vector<std::uint32_t> frequency_;
    std::vector<std::uint32_t> cumulative_;
};

}  // namespace ltri_detail

// Writes a picture's code: modes and runs, by the decoder's contexts.
class Encoder {
public:
    // The mode alone (vertical 1..7 and pass 8); the caller keeps the colour.
    void mode(std::uint32_t mode) {
        encode(modes_[before_ * 9 + last_], mode);
        before_ = last_;
        last_ = mode;
    }

    // Mode 0: two runs, the first of `colour`. A run may be longer than any
    // row, as a damaged file's can.
    void runs(std::uint32_t colour, std::int64_t first, std::int64_t second) {
        mode(0);
        run(colour == 0 ? white_ : black_, first);
        run(colour == 0 ? black_ : white_, second);
    }

    // An all-white row of `width`.
    void white_row(std::int32_t width) { runs(0, width, 0); }

    // The code with its header.
    [[nodiscard]] std::vector<std::uint8_t> finish(std::uint16_t width, std::uint16_t height) {
        ++follow_;
        bit(low_ < ltri_detail::FIRST_QUARTER ? 0 : 1);

        // The decoder reads 17 bits ahead of the last symbol: zeros after it.
        for (int pad = 0; pad < 24 || count_ != 0; ++pad) {
            put(0);
        }

        std::vector<std::uint8_t> file = header(width, height);
        file.insert(file.end(), code_.begin(), code_.end());
        return file;
    }

    static std::vector<std::uint8_t> header(std::uint16_t width, std::uint16_t height) {
        std::vector<std::uint8_t> file{'L', 'T', 'R', 'I', 1, 0, 0, 0, 1, 0};
        file.push_back(static_cast<std::uint8_t>(width));
        file.push_back(static_cast<std::uint8_t>(width >> 8));
        file.push_back(static_cast<std::uint8_t>(height));
        file.push_back(static_cast<std::uint8_t>(height >> 8));
        file.resize(wh::assets::ltri::HEADER_SIZE, 0);
        return file;
    }

private:
    void run(ltri_detail::Model& model, std::int64_t length) {
        while (length > 63) {
            const std::int64_t steps = std::min(length / 64, std::int64_t{40});
            encode(model, std::size_t{63} + static_cast<std::size_t>(steps));
            length -= steps * 64;
        }

        encode(model, static_cast<std::size_t>(length));
    }

    void encode(ltri_detail::Model& model, std::size_t symbol) {
        const std::size_t index = model.index_of(symbol);
        const std::uint32_t range = high_ - low_;
        const std::uint32_t total = model.cumulative(0);
        high_ = low_ + (model.cumulative(index - 1) * range) / total;
        low_ = low_ + (model.cumulative(index) * range) / total;

        // The decoder's order of cases.
        for (;;) {
            using ltri_detail::FIRST_QUARTER;
            using ltri_detail::HALF;
            using ltri_detail::THIRD_QUARTER;

            if (low_ >= HALF) {
                bit(1);
                low_ -= HALF;
                high_ -= HALF;
            } else if (low_ >= FIRST_QUARTER && high_ <= THIRD_QUARTER) {
                ++follow_;
                low_ -= FIRST_QUARTER;
                high_ -= FIRST_QUARTER;
            } else if (high_ <= HALF) {
                bit(0);
            } else {
                break;
            }

            low_ <<= 1;
            high_ <<= 1;
        }

        model.update(index);
    }

    void bit(std::uint32_t value) {
        put(value);

        for (; follow_ > 0; --follow_) {
            put(value ^ 1U);
        }
    }

    void put(std::uint32_t value) {
        byte_ = static_cast<std::uint8_t>((std::uint32_t{byte_} << 1U) | value);

        if (++count_ == 8) {
            code_.push_back(byte_);
            count_ = 0;
            byte_ = 0;
        }
    }

    std::vector<ltri_detail::Model> modes_{81, ltri_detail::Model(9)};
    ltri_detail::Model white_{104};
    ltri_detail::Model black_{104};
    std::uint32_t last_ = 4;
    std::uint32_t before_ = 4;
    std::uint32_t low_ = 0;
    std::uint32_t high_ = 0x20000;
    std::uint32_t follow_ = 0;
    std::uint8_t byte_ = 0;
    int count_ = 0;
    std::vector<std::uint8_t> code_;
};

}  // namespace wh::assets::test

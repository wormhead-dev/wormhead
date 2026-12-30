// SPDX-License-Identifier: GPL-3.0-or-later
// A decoder for 1-bit "LTRI" files: the arithmetic decoder and the rows.
#include <wh/assets/maps/ltri_picture.hh>

#include <maps/ltri_model.hh>

#include <algorithm>
#include <array>
#include <cstring>

namespace wh::assets::ltri {

namespace {

constexpr std::size_t WIDTH_AT = 10;
constexpr std::size_t HEIGHT_AT = 12;

constexpr int REGISTER_BITS = 17;

// The sentinel past every change.
constexpr std::int32_t FAR_AWAY = 30000;
// Each row's list of changes lives in a 0x20000-byte buffer.
constexpr std::size_t ROW_CAPACITY = 0x20000 / sizeof(std::int32_t);

class Decoder {
public:
    explicit Decoder(std::span<const std::uint8_t> code) : code_(code) {}

    // The decode's start: the first 17 bits.
    void start() {
        for (int bit = 0; bit < REGISTER_BITS; ++bit) {
            value_ = value_ * 2 + next_bit();
        }
    }

    // The next symbol of model, which then counts it. Every
    // model has more than one symbol, so the search always runs.
    [[nodiscard]] std::uint32_t symbol(Model& model) {
        const std::uint32_t range = high_ - low_;
        const std::uint32_t total = model.cumulative(0);
        const std::uint32_t target = ((value_ - low_ + 1) * total - 1) / range;
        std::size_t index = 1;
        std::size_t upper = model.symbols();
        while (index < upper) {
            const std::size_t middle = (index + upper) / 2;
            if (target < model.cumulative(middle)) {
                index = middle + 1;
            } else {
                upper = middle;
            }
        }

        high_ = low_ + (model.cumulative(index - 1) * range) / total;
        low_ = low_ + (model.cumulative(index) * range) / total;

        for (;;) {
            if (low_ >= HALF) {
                value_ -= HALF;
                high_ -= HALF;
                low_ -= HALF;
            } else if (low_ >= FIRST_QUARTER && high_ <= THIRD_QUARTER) {
                low_ -= FIRST_QUARTER;
                high_ -= FIRST_QUARTER;
                value_ -= FIRST_QUARTER;
            } else if (high_ > HALF) {
                const std::uint32_t found = model.symbol_at(index);
                model.update(index);
                return found;
            }

            low_ <<= 1;
            high_ <<= 1;
            value_ = value_ * 2 + next_bit();
        }
    }

    // Whether a bit past the code was asked for (the codec's -7); what was
    // decoded since then is not to be used.
    [[nodiscard]] bool exhausted() const { return exhausted_; }

    [[nodiscard]] std::size_t consumed() const { return position_; }

private:
    // Bits from the top of each byte down; zeros past the code's end.
    std::uint32_t next_bit() {
        mask_ = static_cast<std::uint8_t>(mask_ >> 1);

        if (mask_ == 0) {
            if (position_ >= code_.size()) {
                exhausted_ = true;
                return 0;
            }

            byte_ = code_[position_++];
            mask_ = 0x80;
        }

        return (byte_ & mask_) != 0 ? 1U : 0U;
    }

    std::span<const std::uint8_t> code_;
    std::size_t position_ = 0;
    std::uint8_t byte_ = 0;
    std::uint8_t mask_ = 0;
    std::uint32_t low_ = 0;
    std::uint32_t high_ = TOP_VALUE;
    std::uint32_t value_ = 0;
    bool exhausted_ = false;
};

std::uint32_t read_u32(std::span<const std::uint8_t> bytes, std::size_t at) {
    std::uint32_t value = 0;
    std::memcpy(&value, bytes.data() + at, sizeof(value));
    return value;
}

std::uint16_t read_u16(std::span<const std::uint8_t> bytes, std::size_t at) {
    std::uint16_t value = 0;
    std::memcpy(&value, bytes.data() + at, sizeof(value));
    return value;
}

// The most codes a row may take: WORMHEAD's own limit. Codes that draw nothing
// can go on without end, and a few kilobytes hold millions of them. A row
// whose every step moves on takes three codes a pixel at most, so under 6000
// for a drawn map's 1920 pixels.
constexpr std::uint32_t MAX_ROW_CODES = 0x10000;

// The rows' state: the modes' and runs' models, the two modes before, the
// row above's changes.
class Rows {
public:
    Rows(Decoder& decoder, std::int32_t width)
        : decoder_(decoder)
        , width_(width)
        , modes_(MODE_CONTEXTS, Model(MODE_SYMBOLS))
        , white_runs_(RUN_SYMBOLS)
        , black_runs_(RUN_SYMBOLS)
        , above_{-FAR_AWAY, FAR_AWAY, FAR_AWAY, FAR_AWAY} {}

    // One row's changes, every other one a black span's start
    // and the next its end.
    std::expected<std::vector<std::int32_t>, DecodeFailure> next_row() {
        std::vector<std::int32_t> changes{-FAR_AWAY};
        std::int32_t a0 = -1;
        std::uint32_t colour = 0;
        std::size_t above = 1;
        row_codes_ = 0;
        const auto store_black = [&](std::int32_t from, std::int32_t to) {
            if (changes.back() == from) {
                changes.back() = to;
            } else {
                changes.push_back(from);
                changes.push_back(to);
            }
        };
        // b1: the row above's first change past a0 of the other colour.
        const auto find_b1 = [&] {
            if (above_[above] > a0) {
                while (above_[above - 1] > a0) {
                    --above;
                }
            }
            while (above_[above] <= a0) {
                ++above;
            }

            if (((~above) & 1U) != colour) {
                ++above;
            }
        };

        for (;;) {
            if (changes.size() + 3 > ROW_CAPACITY) {
                return std::unexpected(DecodeFailure::ROW_OVERFLOW);
            }

            const std::uint32_t mode = next_code(modes_[before_ * MODE_SYMBOLS + last_]);
            before_ = last_;
            last_ = mode;
            std::int32_t next = 0;

            if (mode == 0) {
                // Two runs, the first of the current colour.
                Model& first_model = colour == 0 ? white_runs_ : black_runs_;
                Model& second_model = colour == 0 ? black_runs_ : white_runs_;
                const std::int32_t first = run(first_model);
                const std::int32_t second = run(second_model);
                a0 = std::max(a0, 0);
                const std::int32_t first_length = std::min(first, width_ - a0);

                if (colour != 0) {
                    store_black(a0, a0 + first_length);
                }

                a0 += first_length;
                const std::int32_t second_length = std::min(second, width_ - a0);

                if (colour == 0) {
                    store_black(a0, a0 + second_length);
                }

                next = a0 + second_length;
            } else if (mode < PASS_MODE) {
                find_b1();
                next = std::min(above_[above], width_) - static_cast<std::int32_t>(mode) + VERTICAL_CENTRE;

                if (colour != 0) {
                    store_black(std::max(a0, 0), next);
                }

                colour ^= 1U;
            } else {
                find_b1();
                ++above;
                next = std::min(above_[above], width_);

                if (colour != 0) {
                    store_black(std::max(a0, 0), next);
                }
            }

            if (decoder_.exhausted()) {
                return std::unexpected(DecodeFailure::TRUNCATED);
            }

            if (row_codes_ > MAX_ROW_CODES) {
                return std::unexpected(DecodeFailure::TOO_MANY_CODES);
            }

            a0 = next;

            if (a0 >= width_) {
                break;
            }
        }

        changes.insert(changes.end(), {FAR_AWAY, FAR_AWAY, FAR_AWAY});
        above_ = changes;
        return changes;
    }

private:
    // A run: codes up to 63 end it; larger ones are steps of 64 pixels. No run
    // passes the row's end, so the steps count no further: a few hundred bytes
    // hold more of them than a number does.
    std::int32_t run(Model& model) {
        std::int32_t total = 0;

        for (;;) {
            const std::uint32_t code = next_code(model);

            // Past the code's end the zeros could go on in steps for ever, and
            // before it the steps could go on past any number.
            if (code <= LAST_TERMINATING_RUN || decoder_.exhausted() || row_codes_ > MAX_ROW_CODES) {
                return total + static_cast<std::int32_t>(code);
            }

            const std::int32_t steps =
                static_cast<std::int32_t>(code) - static_cast<std::int32_t>(LAST_TERMINATING_RUN);
            total = std::min(total + steps * MAKEUP_STEP, width_);
        }
    }

    // The next symbol of model, one more of the row's codes.
    [[nodiscard]] std::uint32_t next_code(Model& model) {
        ++row_codes_;
        return decoder_.symbol(model);
    }

    Decoder& decoder_;
    std::int32_t width_;
    std::vector<Model> modes_;
    Model white_runs_;
    Model black_runs_;
    std::uint32_t last_ = FIRST_MODE;
    std::uint32_t before_ = FIRST_MODE;
    std::uint32_t row_codes_ = 0;  // the codes read since the row's start
    std::vector<std::int32_t> above_;
};

}  // namespace

std::expected<Picture, DecodeFailure> decode(std::span<const std::uint8_t> file) {
    if (file.size() < HEADER_SIZE) {
        return std::unexpected(DecodeFailure::SHORT_HEADER);
    }

    if (read_u32(file, 0) != LTRI_MAGIC) {
        return std::unexpected(DecodeFailure::NOT_LTRI);
    }

    Picture picture;
    picture.width = read_u16(file, WIDTH_AT);
    picture.height = read_u16(file, HEIGHT_AT);

    if (picture.width == 0 || picture.height == 0 || picture.width >= FAR_AWAY || picture.height >= FAR_AWAY) {
        return std::unexpected(DecodeFailure::BAD_SIZE);
    }

    Decoder decoder(file.subspan(HEADER_SIZE));
    decoder.start();
    const std::int32_t width = picture.width;
    Rows rows(decoder, width);
    picture.pixels.assign(std::size_t{picture.width} * picture.height, 0);

    for (std::size_t y = 0; y < picture.height; ++y) {
        const auto changes = rows.next_row();
        if (!changes) {
            return std::unexpected(changes.error());
        }

        // The runs the codec hands on: the first white, from
        // the row's start; each next from one change to the next, its end
        // clipped to the row.
        std::uint8_t* row = picture.pixels.data() + y * picture.width;
        const std::vector<std::int32_t>& at = *changes;
        std::int32_t x = 0;
        std::uint8_t colour = 0;
        std::int32_t length = std::min(at[1], width);

        // x is always the last change, clipped to the row: a change past the
        // row's end makes the next run negative, so no run reaches past it.
        for (std::size_t change = 1;; ++change) {
            if (length < 0) {
                return std::unexpected(DecodeFailure::BACKWARD_RUN);
            }

            std::fill(row + x, row + x + length, colour);
            x += length;
            colour ^= 1U;

            if (at[change] >= FAR_AWAY) {
                break;
            }

            length = std::min(at[change + 1], width) - at[change];
        }
    }

    picture.stream_size = decoder.consumed();
    return picture;
}

}  // namespace wh::assets::ltri

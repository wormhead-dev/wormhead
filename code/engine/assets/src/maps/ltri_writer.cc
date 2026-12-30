// SPDX-License-Identifier: GPL-3.0-or-later
// An encoder for 1-bit "LTRI" files: the arithmetic coder and the choice of
// each row's modes, as the codec makes it.
#include <maps/ltri_model.hh>

#include <wh/assets/maps/ltri_picture.hh>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <span>
#include <vector>

namespace wh::assets::ltri {

namespace {

constexpr std::int32_t MOST_MAKEUP_STEPS = 40;
constexpr std::int32_t VERTICAL_REACH = 3;
// The header's other fields, as the Map editor writes them.
constexpr std::uint32_t FLAGS = 1;
constexpr std::uint16_t PLANES = 1;
constexpr std::uint16_t COLOURS = 2;
constexpr std::uint32_t WHITE = 0xFFFFFF;

class Encoder {
public:
    explicit Encoder(std::vector<std::uint8_t>& out) : out_(out) {}

    void symbol(Model& model, std::uint32_t symbol) {
        const std::size_t index = model.index_of(symbol);
        const std::uint32_t range = high_ - low_;
        const std::uint32_t total = model.cumulative(0);
        high_ = low_ + (model.cumulative(index - 1) * range) / total;
        low_ = low_ + (model.cumulative(index) * range) / total;

        for (;;) {
            if (low_ >= HALF) {
                bit_and_followers(1);
                low_ -= HALF;
                high_ -= HALF;
            } else if (low_ >= FIRST_QUARTER && high_ <= THIRD_QUARTER) {
                ++followers_;
                low_ -= FIRST_QUARTER;
                high_ -= FIRST_QUARTER;
            } else if (high_ <= HALF) {
                bit_and_followers(0);
            } else {
                break;
            }

            low_ <<= 1;
            high_ <<= 1;
        }

        model.update(index);
    }

    // The last bits, and zeros for the bits the decoder reads ahead.
    void finish() {
        constexpr int READ_AHEAD_BITS = 15;
        ++followers_;
        bit_and_followers(low_ < FIRST_QUARTER ? 0 : 1);

        for (int ahead = 0; ahead < READ_AHEAD_BITS || filled_ != 0; ++ahead) {
            bit(0);
        }
    }

private:
    void bit_and_followers(std::uint32_t value) {
        bit(value);

        for (; followers_ > 0; --followers_) {
            bit(value ^ 1U);
        }
    }

    void bit(std::uint32_t value) {
        byte_ = (byte_ << 1) | value;

        if (++filled_ == 8) {
            out_.push_back(static_cast<std::uint8_t>(byte_));
            filled_ = 0;
            byte_ = 0;
        }
    }

    std::vector<std::uint8_t>& out_;
    std::uint32_t low_ = 0;
    std::uint32_t high_ = TOP_VALUE;
    std::uint32_t followers_ = 0;  // bits that turn out the opposite of the next one
    std::uint32_t byte_ = 0;
    int filled_ = 0;
};

// Where a row changes colour, from white at its start on.
std::vector<std::int32_t> changes_of(std::span<const std::uint8_t> row) {
    std::vector<std::int32_t> changes;
    bool black = false;

    for (std::size_t x = 0; x < row.size(); ++x) {
        if ((row[x] != 0) != black) {
            black = !black;
            changes.push_back(static_cast<std::int32_t>(x));
        }
    }

    return changes;
}

class Rows {
public:
    Rows(Encoder& encoder, std::int32_t width)
        : encoder_(encoder)
        , width_(width)
        , modes_(MODE_CONTEXTS, Model(MODE_SYMBOLS))
        , white_runs_(RUN_SYMBOLS)
        , black_runs_(RUN_SYMBOLS) {}

    void write(std::span<const std::uint8_t> row) {
        const std::vector<std::int32_t> changes = changes_of(row);
        std::int32_t at = -1;   // up to where the row is written
        std::size_t next = 0;   // the row's next change; odd ones end black
        std::size_t above = 0;  // the row above's

        while (at < width_) {
            // The row above's first change past `at` to the other colour.
            while (above > 0 && change(above_, above - 1) > at) {
                --above;
            }

            while (change(above_, above) <= at || above % 2 != next % 2) {
                ++above;
            }

            const std::int32_t to = change(changes, next);
            const std::int32_t over = change(above_, above);
            const std::int32_t past = change(above_, above + 1);

            if (past < to) {
                mode(PASS_MODE);
                at = past;
            } else if (std::abs(to - over) <= VERTICAL_REACH) {
                mode(static_cast<std::uint32_t>(over - to + VERTICAL_CENTRE));
                at = to;
                ++next;
            } else {
                const std::int32_t end = change(changes, next + 1);
                const bool black = next % 2 != 0;
                mode(0);
                run(black ? black_runs_ : white_runs_, to - std::max(at, 0));
                run(black ? white_runs_ : black_runs_, end - to);
                at = end;
                next += 2;
            }
        }

        above_ = changes;
    }

private:
    // The change of a row by number: its end past the last one.
    [[nodiscard]] std::int32_t change(const std::vector<std::int32_t>& changes, std::size_t number) const {
        return number < changes.size() ? changes[number] : width_;
    }

    void mode(std::uint32_t mode) {
        encoder_.symbol(modes_[before_ * MODE_SYMBOLS + last_], mode);
        before_ = last_;
        last_ = mode;
    }

    void run(Model& model, std::int32_t length) {
        while (length >= MAKEUP_STEP) {
            const std::int32_t steps = std::min(length / MAKEUP_STEP, MOST_MAKEUP_STEPS);
            encoder_.symbol(model, LAST_TERMINATING_RUN + static_cast<std::uint32_t>(steps));
            length -= steps * MAKEUP_STEP;
        }

        encoder_.symbol(model, static_cast<std::uint32_t>(length));
    }

    Encoder& encoder_;
    std::int32_t width_;
    std::vector<Model> modes_;
    Model white_runs_;
    Model black_runs_;
    std::uint32_t last_ = FIRST_MODE;
    std::uint32_t before_ = FIRST_MODE;
    std::vector<std::int32_t> above_;
};

void put(std::vector<std::uint8_t>& out, std::uint32_t value, int bytes) {
    for (int byte = 0; byte < bytes; ++byte) {
        out.push_back(static_cast<std::uint8_t>(value >> (8 * byte)));
    }
}

}  // namespace

std::vector<std::uint8_t> encode(std::uint16_t width, std::span<const std::uint8_t> pixels) {
    const std::size_t height = pixels.size() / width;
    std::vector<std::uint8_t> file;
    put(file, LTRI_MAGIC, 4);
    put(file, FLAGS, 4);
    put(file, PLANES, 2);
    put(file, width, 2);
    put(file, static_cast<std::uint32_t>(height), 2);
    put(file, 0, 4);  // the resolutions
    put(file, COLOURS, 2);
    put(file, 0, 4);
    put(file, WHITE, 4);
    Encoder encoder(file);
    Rows rows(encoder, width);

    for (std::size_t y = 0; y < height; ++y) {
        rows.write(pixels.subspan(y * width, width));
    }

    encoder.finish();
    return file;
}

}  // namespace wh::assets::ltri

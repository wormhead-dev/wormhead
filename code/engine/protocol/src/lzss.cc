// SPDX-License-Identifier: GPL-3.0-or-later
// The LZSS codec of WA.exe's network packets, its literal flush, bit writer
// and bit reader included; the reader and writer start the way their only
// callers set them up. Both directions were checked against WA.exe.
#include <wh/protocol/lzss.hh>

#include <array>
#include <cassert>

namespace wh::protocol::lzss {

namespace {

// Control bits, most significant first. The stream starts with an empty bit
// byte, and when a bit byte fills the next one is reserved right away.
class BitWriter {
public:
    void bit(bool set) {
        if (set) {
            bytes_[bit_byte_] = static_cast<std::uint8_t>(bytes_[bit_byte_] | (0x80u >> bit_count_));
        }

        if (++bit_count_ == 8) {
            bit_byte_ = bytes_.size();
            bytes_.push_back(0);
            bit_count_ = 0;
        }
    }

    void bits(int count, std::uint32_t value) {
        for (int bit_index = count - 1; bit_index >= 0; --bit_index) {
            bit(((value >> bit_index) & 1u) != 0);
        }
    }

    void raw(std::uint8_t value) { bytes_.push_back(value); }

    std::vector<std::uint8_t> finish() { return std::move(bytes_); }

private:
    std::vector<std::uint8_t> bytes_{0};
    std::size_t bit_byte_ = 0;
    unsigned bit_count_ = 0;
};

// Pending literals, written as one run of up to 256 bytes.
class LiteralRun {
public:
    void add(std::uint8_t value, BitWriter& writer) {
        bytes_[count_++] = value;

        if (count_ == bytes_.size()) {
            flush(writer);
        }
    }

    void flush(BitWriter& writer) {
        if (count_ == 0) {
            return;
        }

        writer.bit(false);
        writer.bits(8, static_cast<std::uint32_t>(count_ - 1));

        for (std::size_t index = 0; index < count_; ++index) {
            writer.raw(bytes_[index]);
        }

        count_ = 0;
    }

private:
    std::array<std::uint8_t, 256> bytes_{};
    std::size_t count_ = 0;
};

// Control bits with one bit of look-ahead: `current_` is what the next read
// returns and `shift_` holds the rest of the bit byte above a sentinel 1, so
// the next byte of the stream is loaded as soon as the sentinel shifts out.
// Past the end of the input every bit reads as -128, which makes any
// multi-bit field negative.
class BitReader {
public:
    explicit BitReader(std::span<const std::uint8_t> data) : data_(data) {
        // An empty packet starts from 0xFF.
        std::uint8_t first = 0xFF;

        if (!data_.empty()) {
            first = data_[0];
            position_ = 1;
        }

        load(first);
    }

    std::int32_t bit() {
        std::int32_t value = current_;
        current_ = static_cast<std::uint8_t>(shift_ >> 7);
        shift_ = static_cast<std::uint8_t>(shift_ << 1);

        if (shift_ == 0) {
            if (position_ < data_.size()) {
                load(data_[position_++]);
            } else {
                value = -128;
            }
        }

        return value;
    }

    // value = value * 2 + bit, wrapping in 32 bits as the original does.
    std::int32_t bits(int count) {
        std::uint32_t value = 0;

        for (int index = 0; index < count; ++index) {
            value = value * 2u + static_cast<std::uint32_t>(bit());
        }

        return static_cast<std::int32_t>(value);
    }

    [[nodiscard]] std::size_t remaining() const { return data_.size() - position_; }

    std::uint8_t raw() {
        assert(position_ < data_.size());
        return data_[position_++];
    }

private:
    void load(std::uint8_t value) {
        current_ = static_cast<std::uint8_t>(value >> 7);
        shift_ = static_cast<std::uint8_t>(value * 2u + 1u);
    }

    std::span<const std::uint8_t> data_;
    std::size_t position_ = 0;
    std::uint8_t shift_ = 0;
    std::uint8_t current_ = 0;
};

struct Match {
    std::size_t length = 0;
    std::size_t distance = 0;
};

// The longest match of at least 3 bytes that starts in the previous 255
// bytes; the earliest candidate wins a tie, and a maximum-length match ends
// the search.
Match longest_match(std::span<const std::uint8_t> input, std::size_t position) {
    Match best;
    const std::size_t window_start = position > WINDOW_SIZE ? position - WINDOW_SIZE : 0;
    for (std::size_t candidate = window_start; candidate < position; ++candidate) {
        std::size_t length = 0;
        while (length < MAX_MATCH_LENGTH && position + length < input.size() &&
               input[candidate + length] == input[position + length]) {
            ++length;
        }

        if (length >= 3 && length > best.length) {
            best = {length, position - candidate};

            if (length == MAX_MATCH_LENGTH) {
                break;
            }
        }
    }

    return best;
}

}  // namespace

std::vector<std::uint8_t> compress(std::span<const std::uint8_t> input) {
    BitWriter writer;
    LiteralRun literals;
    std::size_t position = 0;
    while (position < input.size()) {
        const Match match = longest_match(input, position);
        if (match.length == 0) {
            literals.add(input[position++], writer);
            continue;
        }

        literals.flush(writer);
        writer.bit(true);

        if (match.length < 18) {
            writer.bits(4, static_cast<std::uint32_t>(match.length - 2));
            writer.bits(8, static_cast<std::uint32_t>(match.distance - 1));
        } else {
            writer.bits(4, 0);
            writer.bits(8, static_cast<std::uint32_t>(match.distance));
            writer.bits(8, static_cast<std::uint32_t>(match.length - 18));
        }

        position += match.length;
    }

    literals.flush(writer);
    writer.bit(true);  // the end marker
    writer.bits(4, 0);
    writer.bits(8, 0);
    return writer.finish();
}

std::expected<std::size_t, DecodeError> decompress(std::span<const std::uint8_t> packet,
                                                   std::span<std::uint8_t, MAX_DECODED_SIZE> out) {
    constexpr auto LIMIT = static_cast<std::int32_t>(MAX_DECODED_SIZE);
    BitReader reader(packet);
    std::int32_t produced = 0;
    const auto fail = [&produced](DecodeFailure failure) {
        return std::unexpected(DecodeError{failure, static_cast<std::size_t>(produced)});
    };

    for (;;) {
        if (reader.bit() == 0) {
            const std::int32_t count = reader.bits(8) + 1;
            if (count < 0) {
                return fail(DecodeFailure::TRUNCATED_LITERAL_RUN);
            }

            if (count + produced > LIMIT) {
                return fail(DecodeFailure::OUTPUT_LIMIT);
            }

            if (static_cast<std::size_t>(count) >= reader.remaining()) {
                return fail(DecodeFailure::LITERAL_RUN_PAST_INPUT);
            }

            for (std::int32_t index = 0; index < count; ++index) {
                out[static_cast<std::size_t>(produced++)] = reader.raw();
            }

            continue;
        }

        std::int32_t length = 0;
        std::int32_t distance = 0;

        if (const std::int32_t code = reader.bits(4); code > 0) {
            length = code + 2;
            distance = reader.bits(8) + 1;

            if (distance < 0) {
                return fail(DecodeFailure::TRUNCATED_SHORT_MATCH);
            }
        } else {
            distance = reader.bits(8);

            if (distance == 0) {
                return static_cast<std::size_t>(produced);
            }

            const std::int32_t extra = reader.bits(8);
            if (extra < 0) {
                return fail(DecodeFailure::TRUNCATED_LONG_MATCH);
            }

            length = extra + 18;
        }

        if (produced - distance < 0) {
            return fail(DecodeFailure::DISTANCE_BEFORE_START);
        }

        if (length + produced > LIMIT) {
            return fail(DecodeFailure::OUTPUT_LIMIT);
        }

        for (std::int32_t source = produced - distance, end = produced + length; produced < end;) {
            out[static_cast<std::size_t>(produced++)] = out[static_cast<std::size_t>(source++)];
        }
    }
}

std::int32_t original_result(const std::expected<std::size_t, DecodeError>& result) {
    if (result) {
        return static_cast<std::int32_t>(*result);
    }

    return ~static_cast<std::int32_t>(result.error().produced);
}

}  // namespace wh::protocol::lzss

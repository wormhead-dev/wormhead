// SPDX-License-Identifier: GPL-3.0-or-later
// The .img and .spr pixel decoder, with the bounds WA.exe does not check.
#include <wh/assets/pictures/rle.hh>

namespace wh::assets::rle {

namespace {

constexpr std::uint8_t COPY_FLAG = 0x80;
constexpr unsigned SHORT_COPY_EXTRA = 2;  // a short copy is n + 2 pixels
constexpr unsigned LONG_COPY_EXTRA = 18;  // a long copy is the third byte + 18

struct Copy {
    std::size_t distance;
    std::size_t length;
    std::size_t code_size;
};

}  // namespace

std::expected<Decoded, DecodeFailure> decode(std::span<const std::uint8_t> stream, const Dictionary& dictionary,
                                             std::size_t capacity) {
    Decoded decoded;
    std::vector<std::uint8_t>& out = decoded.pixels;
    std::size_t position = 0;

    for (;;) {
        if (position >= stream.size()) {
            return std::unexpected(DecodeFailure::TRUNCATED);
        }

        const std::uint8_t lead = stream[position];
        if ((lead & COPY_FLAG) == 0) {
            if (out.size() == capacity) {
                return std::unexpected(DecodeFailure::OUTPUT_OVERFLOW);
            }

            out.push_back(dictionary[lead]);
            ++position;
            continue;
        }

        if (position + 1 >= stream.size()) {
            return std::unexpected(DecodeFailure::TRUNCATED);
        }

        const std::size_t distance =
            static_cast<std::size_t>((lead & 7u) << 8) | static_cast<std::size_t>(stream[position + 1]);
        const unsigned count = (lead >> 3) & 15u;
        Copy copy{};
        if (count != 0) {
            copy = {.distance = distance + 1, .length = count + SHORT_COPY_EXTRA, .code_size = 2};
        } else if (distance == 0) {
            decoded.stream_size = position + 2;
            return decoded;
        } else {
            if (position + 2 >= stream.size()) {
                return std::unexpected(DecodeFailure::TRUNCATED);
            }

            copy = {.distance = distance, .length = stream[position + 2] + LONG_COPY_EXTRA, .code_size = 3};
        }

        if (copy.distance > out.size()) {
            return std::unexpected(DecodeFailure::REFERENCE_BEFORE_START);
        }

        if (capacity - out.size() < copy.length) {
            return std::unexpected(DecodeFailure::OUTPUT_OVERFLOW);
        }

        const std::size_t from = out.size() - copy.distance;

        for (std::size_t index = 0; index < copy.length; ++index) {
            out.push_back(out[from + index]);
        }

        position += copy.code_size;
    }
}

}  // namespace wh::assets::rle

// SPDX-License-Identifier: GPL-3.0-or-later
// libFuzzer target for wh::assets::rle. The first two bytes pick the
// capacity, the rest is the stream; the decoder stays within its capacity
// and its input, and decodes the same way twice.
#include <wh/assets/pictures/rle.hh>

#include <cstdint>
#include <exception>
#include <span>

namespace rle = wh::assets::rle;

namespace {

// Every index maps to itself.
constexpr rle::Dictionary identity_dictionary() {
    rle::Dictionary dictionary{};
    for (std::size_t index = 0; index < dictionary.size(); ++index) {
        dictionary[index] = static_cast<std::uint8_t>(index);
    }

    return dictionary;
}

// A broken invariant ends the run; libFuzzer reports it as a crash.
void require(bool condition) {
    if (!condition) {
        std::terminate();
    }
}

}  // namespace

// libFuzzer calls it; declared first for -Wmissing-prototypes.
extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size);

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size) {
    const std::span<const std::uint8_t> input(data, size);
    if (input.size() < 2) {
        return 0;
    }

    const std::size_t capacity = static_cast<std::size_t>(input[0] | (input[1] << 8)) * 4;
    const auto stream = input.subspan(2);
    constexpr rle::Dictionary DICTIONARY = identity_dictionary();

    const auto decoded = rle::decode(stream, DICTIONARY, capacity);
    if (decoded) {
        require(decoded->pixels.size() <= capacity);
        require(decoded->stream_size >= 2 && decoded->stream_size <= stream.size());
        // Decoding only the bytes it used gives the same pixels.
        const auto again = rle::decode(stream.first(decoded->stream_size), DICTIONARY, capacity);
        require(again && again->pixels == decoded->pixels && again->stream_size == decoded->stream_size);
    } else {
        const auto again = rle::decode(stream, DICTIONARY, capacity);
        require(!again && again.error() == decoded.error());
    }

    return 0;
}

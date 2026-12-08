// SPDX-License-Identifier: GPL-3.0-or-later
// libFuzzer target for wh::protocol::lzss. Each input is used as a packet
// (decompress terminates, writes nothing past what it reports, and agrees
// with original_result) and as a payload (compress is deterministic, and its
// output decompresses back for payloads within the decoder's limit).
#include <wh/protocol/lzss.hh>

#include <algorithm>
#include <array>
#include <cstdint>
#include <exception>
#include <span>

namespace lzss = wh::protocol::lzss;

namespace {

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

    constexpr std::uint8_t UNTOUCHED = 0xA5;
    std::array<std::uint8_t, lzss::MAX_DECODED_SIZE> out{};
    out.fill(UNTOUCHED);
    const auto decoded = lzss::decompress(input, out);
    const std::size_t written = decoded ? *decoded : decoded.error().produced;
    require(written <= out.size());
    require(std::ranges::all_of(std::span(out).subspan(written), [](std::uint8_t byte) { return byte == UNTOUCHED; }));
    require(lzss::original_result(decoded) ==
            (decoded ? static_cast<std::int32_t>(*decoded) : ~static_cast<std::int32_t>(written)));

    const auto packet = lzss::compress(input);
    require(packet == lzss::compress(input));

    if (size <= lzss::MAX_DECODED_SIZE) {
        std::array<std::uint8_t, lzss::MAX_DECODED_SIZE> back{};
        const auto result = lzss::decompress(packet, back);
        require(result && *result == size && std::ranges::equal(input, std::span(back).first(size)));
    }

    return 0;
}

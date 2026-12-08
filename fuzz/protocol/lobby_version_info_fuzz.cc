// SPDX-License-Identifier: GPL-3.0-or-later
// libFuzzer target for wh::protocol::lobby's version blob. The input is a blob
// as the lobby reads it, and its first bytes also pick a player's language,
// country, address, edition and build stamp for the encoder. Checks: no crash
// or sanitizer report, a language read is one of WA.exe's nine, and every
// encoded blob is a C string that reads back what it was made from.
#include <wh/protocol/lobby/version_info.hh>

#include <algorithm>
#include <cstdint>
#include <exception>
#include <span>

namespace lobby = wh::protocol::lobby;

namespace {

// A broken invariant ends the run; libFuzzer reports it as a crash.
void require(bool condition) {
    if (!condition) {
        std::terminate();
    }
}

std::uint32_t word(std::span<const std::uint8_t> bytes, std::size_t at) {
    std::uint32_t value = 0;

    for (std::size_t index = 0; index < 4 && at + index < bytes.size(); ++index) {
        value |= static_cast<std::uint32_t>(bytes[at + index]) << (8 * index);
    }

    return value;
}

}  // namespace

// libFuzzer calls it; declared first for -Wmissing-prototypes.
extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size);

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size) {
    const std::span<const std::uint8_t> input(data, size);
    const lobby::VersionRecord record = lobby::decode_version_info(input);
    require(record.language >= -1 && record.language < 9);

    const std::uint32_t picks = word(input, 0);
    lobby::VersionInfo info{
        .language = std::nullopt,
        .country = static_cast<std::uint16_t>(word(input, 4)),
        .address = word(input, 8),
        .edition = (picks & 2) != 0 ? lobby::Edition::STEAM : lobby::Edition::CD,
        .time_stamp = word(input, 12),
    };

    if ((picks & 1) != 0) {
        info.language = static_cast<std::uint8_t>((picks >> 8) % 9);
    }

    const lobby::VersionBlob blob = lobby::encode_version_info(info);
    require(std::ranges::find(blob, std::uint8_t{0}) != blob.end());
    const lobby::VersionRecord back = lobby::decode_version_info(blob);
    require(back.tag0 == 1148 && back.version == lobby::LOGIC_VERSION && back.address == info.address);
    require(back.country == info.country);
    require(back.language == (info.language ? *info.language : -1));
    const auto edition = static_cast<std::uint32_t>(info.edition);
    require(back.build == edition + (3 * (info.time_stamp / 3)));
    return 0;
}

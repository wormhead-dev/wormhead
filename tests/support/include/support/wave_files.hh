// SPDX-License-Identifier: GPL-3.0-or-later
// Test helpers: small RIFF WAVE files built in memory, and a game folder of
// them the classic bank reads through its FileSource.
#pragma once

#include <wh/audio/bank/classic_bank.hh>
#include <wh/ids/ascii.hh>

#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace wh::audio::test {

using Bytes = std::vector<std::uint8_t>;

inline void put_u16(Bytes& bytes, std::uint32_t value) {
    bytes.push_back(static_cast<std::uint8_t>(value & 0xFFU));
    bytes.push_back(static_cast<std::uint8_t>((value >> 8U) & 0xFFU));
}

inline void put_u32(Bytes& bytes, std::uint32_t value) {
    put_u16(bytes, value & 0xFFFFU);
    put_u16(bytes, value >> 16U);
}

inline void put_tag(Bytes& bytes, std::string_view tag) {
    for (const char letter : tag) {
        bytes.push_back(static_cast<std::uint8_t>(letter));
    }
}

struct WaveSpec {
    std::uint16_t channels = 1;
    std::uint32_t rate = 11025;
    std::uint16_t bits = 16;
    Bytes data{};
    bool with_data = true;
    std::uint32_t declared_data = 0xFFFFFFFF;  // the "data" size field, when it should differ
    std::uint32_t declared_riff = 0;           // the RIFF size field, when it should differ
};

// A PCM RIFF WAVE: "fmt " of 16 bytes, then "data" (unless left out).
inline Bytes wave(const WaveSpec& spec) {
    Bytes file;
    put_tag(file, "RIFF");
    put_u32(file, 0);
    put_tag(file, "WAVE");
    put_tag(file, "fmt ");
    put_u32(file, 16);
    const auto align = static_cast<std::uint16_t>(spec.channels * spec.bits / 8);
    put_u16(file, 1);
    put_u16(file, spec.channels);
    put_u32(file, spec.rate);
    put_u32(file, spec.rate * align);
    put_u16(file, align);
    put_u16(file, spec.bits);

    if (spec.with_data) {
        put_tag(file, "data");
        put_u32(file,
                spec.declared_data != 0xFFFFFFFF ? spec.declared_data : static_cast<std::uint32_t>(spec.data.size()));
        file.insert(file.end(), spec.data.begin(), spec.data.end());

        if (spec.data.size() % 2 != 0) {
            file.push_back(0);
        }
    }

    const auto riff = spec.declared_riff != 0 ? spec.declared_riff : static_cast<std::uint32_t>(file.size() - 8);

    for (unsigned index = 0; index < 4; ++index) {
        file[4 + index] = static_cast<std::uint8_t>((riff >> (8U * index)) & 0xFFU);
    }

    return file;
}

// 16-bit little-endian samples as bytes.
inline Bytes samples16(const std::vector<std::int16_t>& values) {
    Bytes bytes;

    for (const std::int16_t value : values) {
        put_u16(bytes, static_cast<std::uint16_t>(value));
    }

    return bytes;
}

// A game folder in memory, looked up by WA.exe's path without regard to case.
class Folder {
public:
    void add(std::string_view path, Bytes bytes) { files_[wh::ids::ascii_lowered(path)] = std::move(bytes); }

    [[nodiscard]] FileSource source() const {
        return [this](std::string_view path) -> std::optional<Bytes> {
            const auto found = files_.find(wh::ids::ascii_lowered(path));
            if (found == files_.end()) {
                return std::nullopt;
            }

            return found->second;
        };
    }

private:
    std::map<std::string, Bytes> files_;
};

}  // namespace wh::audio::test

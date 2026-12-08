// SPDX-License-Identifier: GPL-3.0-or-later
// Builds little-endian test files field by field, so each test shows the
// layout it feeds the reader.
#pragma once

#include <wh/assets/pictures/rgb.hh>

#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <span>
#include <string_view>
#include <utility>
#include <vector>

namespace wh::assets::test {

using Bytes = std::vector<std::uint8_t>;

class BytesBuilder {
public:
    BytesBuilder& u8(std::uint8_t value) {
        bytes_.push_back(value);
        return *this;
    }

    BytesBuilder& u16(std::uint16_t value) {
        u8(static_cast<std::uint8_t>(value));
        return u8(static_cast<std::uint8_t>(value >> 8));
    }

    BytesBuilder& u32(std::uint32_t value) {
        u16(static_cast<std::uint16_t>(value));
        return u16(static_cast<std::uint16_t>(value >> 16));
    }

    BytesBuilder& s16(std::int16_t value) { return u16(static_cast<std::uint16_t>(value)); }

    BytesBuilder& bytes(std::span<const std::uint8_t> values) {
        bytes_.insert(bytes_.end(), values.begin(), values.end());
        return *this;
    }

    BytesBuilder& bytes(std::initializer_list<std::uint8_t> values) {
        bytes_.insert(bytes_.end(), values.begin(), values.end());
        return *this;
    }

    BytesBuilder& text(std::string_view value) {
        for (const char character : value) {
            u8(static_cast<std::uint8_t>(character));
        }

        return *this;
    }

    BytesBuilder& rgb(Rgb colour) { return u8(colour.red).u8(colour.green).u8(colour.blue); }

    BytesBuilder& zeros(std::size_t count) {
        bytes_.insert(bytes_.end(), count, std::uint8_t{0});
        return *this;
    }

    // Pads with zeros to a multiple of 4.
    BytesBuilder& align4() { return zeros((4 - bytes_.size() % 4) % 4); }

    // Overwrites the u32 at `offset`.
    BytesBuilder& patch_u32(std::size_t offset, std::uint32_t value) {
        for (std::size_t index = 0; index < 4; ++index) {
            bytes_[offset + index] = static_cast<std::uint8_t>(value >> (8 * index));
        }

        return *this;
    }

    [[nodiscard]] std::size_t size() const { return bytes_.size(); }

    [[nodiscard]] const Bytes& get() const { return bytes_; }

    [[nodiscard]] Bytes take() { return std::move(bytes_); }

private:
    Bytes bytes_;
};

}  // namespace wh::assets::test

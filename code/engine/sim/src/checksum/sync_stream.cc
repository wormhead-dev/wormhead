// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/sim/checksum/sync_stream.hh>

namespace wh::sim {

namespace {

constexpr std::uint8_t FILLER = 0xFF;

}  // namespace

void SyncStream::align(std::size_t boundary) {
    const std::size_t aligned = (bytes_.size() + boundary - 1) / boundary * boundary;
    bytes_.resize(aligned, FILLER);
}

void SyncStream::block(std::span<const std::uint8_t> bytes) {
    align(4);
    bytes_.insert(bytes_.end(), bytes.begin(), bytes.end());
}

void SyncStream::dword(std::uint32_t value) {
    align(4);

    for (int shift = 0; shift < 32; shift += 8) {
        bytes_.push_back(static_cast<std::uint8_t>(value >> shift));
    }
}

void SyncStream::word(std::uint16_t value) {
    align(2);
    bytes_.push_back(static_cast<std::uint8_t>(value));
    bytes_.push_back(static_cast<std::uint8_t>(value >> 8));
}

void SyncStream::byte(std::uint8_t value) { bytes_.push_back(value); }

}  // namespace wh::sim

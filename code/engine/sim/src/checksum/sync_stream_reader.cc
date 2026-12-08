// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/sim/checksum/sync_stream_reader.hh>

namespace wh::sim {

std::span<const std::uint8_t> SyncStreamReader::take(std::size_t boundary, std::size_t size) {
    const std::size_t start = (position_ + boundary - 1) / boundary * boundary;
    if (failed_ || start > bytes_.size() || bytes_.size() - start < size) {
        failed_ = true;
        return {};
    }

    position_ = start + size;
    return bytes_.subspan(start, size);
}

std::span<const std::uint8_t> SyncStreamReader::block(std::size_t size) { return take(4, size); }

std::uint32_t SyncStreamReader::dword() {
    const auto bytes = take(4, 4);
    std::uint32_t value = 0;
    for (std::size_t index = 0; index < bytes.size(); ++index) {
        value |= static_cast<std::uint32_t>(bytes[index]) << (8 * index);
    }

    return value;
}

std::uint16_t SyncStreamReader::word() {
    const auto bytes = take(2, 2);
    return bytes.empty() ? std::uint16_t{0} : static_cast<std::uint16_t>(bytes[0] | bytes[1] << 8);
}

std::uint8_t SyncStreamReader::byte() {
    const auto bytes = take(1, 1);
    return bytes.empty() ? std::uint8_t{0} : bytes[0];
}

}  // namespace wh::sim

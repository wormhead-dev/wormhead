// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/sim/state/setup_fields.hh>

#include <algorithm>
#include <bit>
#include <cassert>

namespace wh::sim {

SetupFields setup_fields_of(std::span<const std::uint8_t> bytes) {
    assert(bytes.size() >= sizeof(SetupFields));
    std::array<std::uint8_t, sizeof(SetupFields)> image{};
    std::ranges::copy(bytes.first(sizeof(SetupFields)), image.begin());
    return std::bit_cast<SetupFields>(image);
}

}  // namespace wh::sim

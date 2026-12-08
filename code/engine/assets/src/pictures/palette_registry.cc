// SPDX-License-Identifier: GPL-3.0-or-later
// The palette registry.
#include <wh/assets/pictures/palette_registry.hh>

#include <algorithm>
#include <cstdlib>

namespace wh::assets {

PaletteRegistry::PaletteRegistry(std::uint8_t first_index, std::uint8_t last_index)
    : first_index_(first_index)
    , last_index_(last_index) {
    reset();
}

// The free list holds last_index downwards, so popping from its end hands
// out first_index first.
void PaletteRegistry::reset() {
    free_count_ = first_index_ <= last_index_ ? static_cast<std::size_t>(last_index_ - first_index_) + 1 : 0;

    for (std::size_t slot = 0; slot < free_count_; ++slot) {
        free_[slot] = static_cast<std::uint8_t>(last_index_ - slot);
    }

    added_count_ = 0;
    in_use_.fill(false);
}

std::optional<std::uint8_t> PaletteRegistry::find_or_add(Rgb colour) {
    // WA.exe skips index 0 while searching.
    const auto found =
        std::ranges::find_if(added(), [&](std::uint8_t index) { return index != 0 && colours_[index] == colour; });
    if (found != added().end()) {
        return *found;
    }

    if (free_count_ == 0) {
        return std::nullopt;
    }

    const std::uint8_t index = free_[--free_count_];
    added_[added_count_++] = index;
    colours_[index] = colour;
    in_use_[index] = true;
    changed_ = true;
    return index;
}

std::optional<NearestColour> PaletteRegistry::find_nearest(Rgb colour) const {
    constexpr std::int32_t LARGEST_DISTANCE = 3 * 255 + 5 * 255 + 2 * 255;  // WA.exe scales by 765 = 3 * 255
    constexpr std::int32_t ERROR_SCALE = 765;
    std::optional<NearestColour> nearest;
    std::int32_t best = LARGEST_DISTANCE + 1;

    for (const std::uint8_t index : added()) {
        if (index == 0) {
            continue;
        }

        const Rgb& candidate = colours_[index];
        const std::int32_t distance = 3 * std::abs(candidate.red - colour.red) +
                                      5 * std::abs(candidate.green - colour.green) +
                                      2 * std::abs(candidate.blue - colour.blue);
        if (distance == 0) {
            return NearestColour{.index = index, .error = 0};
        }

        if (distance < best) {
            best = distance;
            nearest = NearestColour{.index = index, .error = 0};
        }
    }

    if (nearest) {
        nearest->error = best * 100 / ERROR_SCALE;
    }

    return nearest;
}

}  // namespace wh::assets

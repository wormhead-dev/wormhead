// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/renderer/art/palette_slots.hh>

#include <cstddef>

namespace wh::renderer {

namespace {

constexpr std::size_t LAST_SLOT = 255;
constexpr std::size_t END_SENTINEL = 256;
constexpr std::int32_t SPRITES_COUNT = 0x69;
constexpr std::int32_t NUMBERED_EXTRA = 5;
constexpr std::int32_t OLD_VERSION_FROM = -1;
constexpr std::int32_t WATER_COUNT = 0x20;
constexpr std::int32_t LANDSCAPE_COUNT = 0x70;

}  // namespace

PaletteSlots::PaletteSlots() {
    free_.fill(SlotState::FREE);
    free_.front() = SlotState::TAKEN;
    free_.at(LAST_SLOT) = SlotState::TAKEN;
    free_.at(END_SENTINEL) = SlotState::END;
}

// A run of indices taken from the free list.
std::optional<std::uint8_t> PaletteSlots::take(std::int32_t count) {
    std::int32_t examined = 0;
    std::int32_t run = 0;
    while (run != count) {
        const SlotState slot = free_.at(static_cast<std::size_t>(examined));
        ++examined;

        if (slot == SlotState::TAKEN) {
            run = 0;
            continue;
        }

        ++run;

        if (slot == SlotState::END) {
            return std::nullopt;
        }
    }

    const std::int32_t base = examined - count;

    for (std::int32_t index = 0; index < count; ++index) {
        free_.at(static_cast<std::size_t>(base) + static_cast<std::size_t>(index)) = SlotState::TAKEN;
    }

    return static_cast<std::uint8_t>(base);
}

void PaletteSlots::give_back(std::uint8_t first, std::uint8_t last) {
    for (std::size_t index = first; index <= last; ++index) {
        free_.at(index) = SlotState::FREE;
    }
}

// A bank over a run of indices.
std::optional<assets::PaletteRegistry> create_bank(PaletteSlots& slots, std::int32_t count) {
    const auto base = slots.take(count);
    if (!base) {
        return std::nullopt;
    }

    return assets::PaletteRegistry(*base, static_cast<std::uint8_t>(*base + count - 1));
}

// The match's three banks.
std::optional<SpriteBanks> create_sprite_banks(PaletteSlots& slots, bool numbered_archive, std::int32_t logic_version) {
    std::int32_t sprites = SPRITES_COUNT;

    if (numbered_archive) {
        sprites += NUMBERED_EXTRA;
    } else if (logic_version < OLD_VERSION_FROM) {
        --sprites;
    }

    auto sprite_bank = create_bank(slots, sprites);
    auto water_bank = create_bank(slots, WATER_COUNT);
    auto landscape_bank = create_bank(slots, LANDSCAPE_COUNT);
    if (!sprite_bank || !water_bank || !landscape_bank) {
        return std::nullopt;
    }

    return SpriteBanks{.sprites = *sprite_bank, .water = *water_bank, .landscape = *landscape_bank};
}

}  // namespace wh::renderer

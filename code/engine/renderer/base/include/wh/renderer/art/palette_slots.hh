// SPDX-License-Identifier: GPL-3.0-or-later
// wh::renderer::PaletteSlots -- the display driver's free list of palette
// indices (257 entries ending in a sentinel) and the three banks a match carves
// out of it: sprites, water and landscape, each a wh::assets::PaletteRegistry
// over its run of indices.
#pragma once

#include <wh/assets/pictures/palette_registry.hh>

#include <array>
#include <cstdint>
#include <optional>

namespace wh::renderer {

// An entry of the slot list: its index taken or free, or the sentinel that
// ends the list.
enum class SlotState : std::int32_t {
    END = -1,
    TAKEN = 0,
    FREE = 1,
};

class PaletteSlots {
public:
    // As the display driver's construction leaves it: index 0 taken, 1..254
    // free, 255 taken (seeded free, then taken back).
    PaletteSlots();

    // The first run of `count` free indices, now taken; nothing when the list
    // ends first.
    [[nodiscard]] std::optional<std::uint8_t> take(std::int32_t count);

    // The run back on the list (the CD icon's warm-up bank's release).
    void give_back(std::uint8_t first, std::uint8_t last);

    [[nodiscard]] bool is_free(std::uint8_t index) const { return free_.at(index) == SlotState::FREE; }

private:
    std::array<SlotState, 257> free_{};
};

// One bank: a registry over a run the slots gave.
[[nodiscard]] std::optional<assets::PaletteRegistry> create_bank(PaletteSlots& slots, std::int32_t count);

struct SpriteBanks {
    assets::PaletteRegistry sprites;    // bank 1
    assets::PaletteRegistry water;      // bank 2
    assets::PaletteRegistry landscape;  // bank 3
};

// Banks of 105, 32 and 112 indices, in that order; the sprites' bank has 110
// from a numbered Gfx archive, and 104 below logic version -1.
[[nodiscard]] std::optional<SpriteBanks> create_sprite_banks(PaletteSlots& slots, bool numbered_archive,
                                                             std::int32_t logic_version);

}  // namespace wh::renderer

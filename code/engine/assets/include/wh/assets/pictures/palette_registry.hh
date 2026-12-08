// SPDX-License-Identifier: GPL-3.0-or-later
// wh::assets::PaletteRegistry -- the shared 256-colour palette that WA.exe
// 3.8.1 builds while it loads images and sprites.
//
// A registry owns a range of palette indices. Each colour an image or sprite
// brings gets the index it already has, or the lowest free index of the
// range, and the loaders rewrite the file's pixels to those indices. Which
// index a colour gets therefore depends on everything loaded before it into
// the same registry, which is why the loaders take the registry WA.exe uses
// for them instead of returning their own palettes.
//
// WA.exe's quirks, kept:
//   - the search walks the added indices in the order they were added and
//     skips index 0, so a colour that was given index 0 (a range starting at
//     0) is never found again and the next request adds it a second time;
//   - when the range is full WA.exe returns -1, and every caller stores its
//     low byte, so the pixels map to 0xFF (full_registry_index).
#pragma once

#include <wh/assets/pictures/rgb.hh>

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>

namespace wh::assets {

// What the loaders write for a colour a full registry cannot take: the low
// byte of WA.exe's -1.
inline constexpr std::uint8_t FULL_REGISTRY_INDEX = 0xFF;

// The closest colour a registry has (see PaletteRegistry::find_nearest).
struct NearestColour {
    std::uint8_t index = 0;
    // The distance as a percentage of the largest possible one:
    // distance * 100 / 765, truncated; 0 for an exact match.
    std::int32_t error = 0;
};

class PaletteRegistry {
public:
    // A registry handing out first_index..last_index, lowest first. A range
    // with first_index above last_index has no free index; WA.exe's own
    // callers never build one (it would read past its free list).
    PaletteRegistry(std::uint8_t first_index, std::uint8_t last_index);

    // The index of `colour`, added at the lowest free index when the registry
    // does not have it yet. Nothing when it is new and the range is full.
    [[nodiscard]] std::optional<std::uint8_t> find_or_add(Rgb colour);

    // The byte a loader writes into its pixel table for `colour`: the index,
    // or full_registry_index.
    [[nodiscard]] std::uint8_t index_byte(Rgb colour) { return find_or_add(colour).value_or(FULL_REGISTRY_INDEX); }

    // The added colour closest to `colour` by 3|dR| + 5|dG| + 2|dB|, the
    // first one in the order added on a tie, skipping index 0. Nothing when
    // no other index has been added (WA.exe returns index 0).
    [[nodiscard]] std::optional<NearestColour> find_nearest(Rgb colour) const;

    // Forgets every colour and frees the whole range again. The colours
    // themselves stay readable through colour() and changed() keeps its
    // value, as in WA.exe.
    void reset();

    [[nodiscard]] std::uint8_t first_index() const { return first_index_; }

    [[nodiscard]] std::uint8_t last_index() const { return last_index_; }

    // The colour last stored at `index` (black before any).
    [[nodiscard]] Rgb colour(std::uint8_t index) const { return colours_[index]; }

    [[nodiscard]] bool in_use(std::uint8_t index) const { return in_use_[index]; }

    // The indices in the order they were added.
    [[nodiscard]] std::span<const std::uint8_t> added() const { return std::span(added_).first(added_count_); }

    [[nodiscard]] std::size_t free_count() const { return free_count_; }

    // Set when a colour is added. The display clears it once it has uploaded
    // the palette; reset() leaves it alone.
    [[nodiscard]] bool changed() const { return changed_; }

    void clear_changed() { changed_ = false; }

private:
    std::uint8_t first_index_;
    std::uint8_t last_index_;
    std::array<Rgb, 256> colours_{};             // WA.exe keeps a fourth byte, never compared
    std::array<bool, 256> in_use_{};
    std::array<std::uint8_t, 256> free_{};       // popped from the end
    std::size_t free_count_ = 0;
    std::array<std::uint8_t, 256> added_{};
    std::size_t added_count_ = 0;
    bool changed_ = false;
};

}  // namespace wh::assets

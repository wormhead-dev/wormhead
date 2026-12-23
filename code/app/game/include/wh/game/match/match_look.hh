// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <cstdint>
#include <string_view>

namespace wh::game {

// How a match's world is lit: Off draws it unlit; Low gives the ordinary fixed
// ambient light and the glow of explosions and fires; High replaces that with
// the radiance cascades' global illumination. Only the SDL renderer draws
// either lighting level; the CPU draws WA.exe's picture.
enum class LightingLevel : std::uint8_t {
    OFF,
    LOW,
    HIGH,
};

// The lowercase name the settings file's logs use for `level`: "off", "low" or
// "high".
[[nodiscard]] constexpr std::string_view lighting_name(LightingLevel level) {
    switch (level) {
    case LightingLevel::OFF:
        return "off";
    case LightingLevel::LOW:
        return "low";
    case LightingLevel::HIGH:
        return "high";
    }

    return "off";
}

// How a match is drawn, as the player sets it: WA's display options, with WA's
// own defaults, and the GPU effects, with the drop shadow, Low lighting,
// particles and bloom on at first. They change what is shown and never the
// match. A match's keys change them as it plays, and WA keeps them for the
// next match (saved to the registry after every match, read back at the start
// of the next).
struct MatchLook {
    // The detail level Insert steps through in a match: at 0 a flat sky and
    // the water's middle front row; from 1 all the water's front rows and
    // its front strip; from 2 the sky in colour bands, the water's back rows
    // and the band behind the land; from 3 the smooth sky gradient and
    // debris pushed by explosions; from 4 that debris moved and drawn; at 5
    // the backdrop's sprites and the drifting decor.
    static constexpr std::int32_t MOST_DETAIL = 5;

    std::int32_t detail = MOST_DETAIL;
    // The worms' name and health tags and the crates' labels drawn
    // see-through (Options\InfoTransparency), off out of the box.
    bool see_through_tags = false;
    // While a recording plays: the clocks to parts of a second, the game
    // speed to more digits, every mine's fuse and every shot's in flight,
    // and what each crate holds (Options\InfoSpy). A match played live shows
    // none of it.
    bool replay_info = true;
    // The teams' energy bars slid into sight (Options\EnergyBar), which
    // Shift+Delete slides out and back in.
    bool energy_bars = true;
    // The land and the things in the world cast a darker copy of themselves
    // on the sky and the scenery behind them.
    bool drop_shadow = true;
    // The world's lighting: Off, Low's ordinary ambient light and explosion
    // and fire glow, or High's radiance cascades tracing the frame's lights
    // through the world with shadowed casters and sky enclosure shade.
    LightingLevel lighting = LightingLevel::LOW;
    // Embers, dust and splashes are drawn soft over the world.
    bool particles = true;
    // The brightest parts of the world glow softly over what is around them.
    bool bloom = true;

    // Whether the world takes Low or High lighting; false for Off.
    [[nodiscard]] constexpr bool lighting_on() const { return lighting != LightingLevel::OFF; }

    // Whether High's radiance cascades replace Low's ordinary lighting.
    [[nodiscard]] constexpr bool global_illumination_on() const { return lighting == LightingLevel::HIGH; }

    bool operator==(const MatchLook&) const = default;
};

}  // namespace wh::game

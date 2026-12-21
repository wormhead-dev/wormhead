// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <cstdint>

namespace wh::game {

// How a match is drawn, as the player sets it: WA's display options, with WA's
// own defaults, and the GPU effects, on at first except global illumination,
// which starts off. They change what is shown and never the match. A match's
// keys change them as it plays, and WA keeps them for the next match (saved to
// the registry after every match, read back at the start of the next).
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
    // The world takes a dusky ambient light and the glow of explosions and
    // fires.
    bool lighting = true;
    // Embers, dust and splashes are drawn soft over the world.
    bool particles = true;
    // The brightest parts of the world glow softly over what is around them.
    bool bloom = true;
    // The world is lit by the frame's lights as they travel through it, their
    // shadow blocked by the land and the things that cast one, and land and
    // objects under caves, overhangs and pits lose some sky light. It replaces
    // lighting whenever it is on. Only the SDL renderer draws it.
    bool global_illumination = false;

    bool operator==(const MatchLook&) const = default;
};

}  // namespace wh::game

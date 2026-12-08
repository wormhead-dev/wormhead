// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <string>
#include <string_view>

namespace wh::app {

// A team's colour, 0 to 5: "Red", "Blue", "Green", "Yellow", "Magenta" or
// "Cyan"; none past them.
[[nodiscard]] std::string_view colour_name(int colour);

// A team's worms as its line says them: "1 worm", "4 worms".
[[nodiscard]] std::string worms_text(int worms);

// A team's handicap: "None", "-25% energy" or "+25% energy".
[[nodiscard]] std::string_view handicap_text(int handicap);

// A team's handicap as its line says it: "no handicap", or as
// handicap_text().
[[nodiscard]] std::string_view handicap_line(int handicap);

// A team's handicap as a mark beside its name: "+25%" or "-25%", none
// without one.
[[nodiscard]] std::string_view handicap_mark(int handicap);

}  // namespace wh::app

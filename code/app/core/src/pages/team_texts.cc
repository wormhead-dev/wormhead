// SPDX-License-Identifier: GPL-3.0-or-later
#include <pages/team_texts.hh>

#include <wh/game/match/match_teams.hh>

#include <array>
#include <cstddef>
#include <format>
#include <string>
#include <string_view>
#include <utility>

namespace wh::app {

namespace {

constexpr std::array<std::string_view, game::TEAM_COLOURS> COLOUR_NAMES{"Red",    "Blue",    "Green",
                                                                        "Yellow", "Magenta", "Cyan"};

}  // namespace

std::string_view colour_name(int colour) {
    return colour >= 0 && std::cmp_less(colour, COLOUR_NAMES.size()) ? COLOUR_NAMES.at(static_cast<std::size_t>(colour))
                                                                     : std::string_view();
}

std::string worms_text(int worms) { return worms == 1 ? std::string("1 worm") : std::format("{} worms", worms); }

std::string_view handicap_text(int handicap) {
    if (handicap < 0) {
        return "-25% energy";
    }

    return handicap > 0 ? "+25% energy" : "None";
}

std::string_view handicap_line(int handicap) {
    return handicap == 0 ? std::string_view("no handicap") : handicap_text(handicap);
}

std::string_view handicap_mark(int handicap) {
    if (handicap < 0) {
        return "-25%";
    }

    return handicap > 0 ? "+25%" : "";
}

}  // namespace wh::app

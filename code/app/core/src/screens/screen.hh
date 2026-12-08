// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <screens/loading_screen.hh>
#include <screens/match_screen.hh>
#include <screens/menu_screen.hh>

#include <variant>

namespace wh::app {

// The screen the app is on: the menu, a match loading, or a match playing.
// A class rather than an alias, so that app.hh can name it without the
// screens' headers.
class Screen : public std::variant<MenuScreen, LoadingScreen, MatchScreen> {
public:
    using variant::variant;
};

}  // namespace wh::app

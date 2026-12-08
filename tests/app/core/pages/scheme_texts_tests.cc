// SPDX-License-Identifier: GPL-3.0-or-later
#include <pages/scheme_texts.hh>

#include <wh/game/schemes/match_scheme.hh>
#include <wh/match_setup/quick_options.hh>
#include <wh/rmlui/page_values.hh>

#include <support/builtin_schemes_program.hh>

#include <catch2/catch_test_macros.hpp>

#include <cstddef>
#include <set>
#include <string>
#include <variant>

using wh::app::no_scheme_values;
using wh::app::scheme_values;
using wh::game::MatchScheme;
using wh::match_setup::QuickOption;
using wh::match_setup::StepEnds;
using wh::match_setup::StepWay;
using wh::rmlui::PageValue;
using wh::rmlui::PageValues;

namespace {

// The text the page shows for `name`.
std::string shown(const MatchScheme& scheme, const std::string& name) {
    const PageValues values = scheme_values(scheme);
    const auto value = values.find(name);
    REQUIRE(value != values.end());
    REQUIRE(std::holds_alternative<std::string>(value->second));
    return std::get<std::string>(value->second);
}

// The texts `option` shows as it steps up round all of its values, by
// `name`.
std::set<std::string> round_of(QuickOption option, const std::string& name, std::size_t steps) {
    MatchScheme scheme(wh::assets::test::made_builtin_schemes());
    std::set<std::string> texts;
    for (std::size_t step = 0; step < steps; ++step) {
        texts.insert(shown(scheme, name));
        scheme.step_quick_option(option, StepWay::UP, StepEnds::WRAP);
    }

    return texts;
}

}  // namespace

TEST_CASE("a scheme shows its name and its quick options as WA's lobby does", "[app]") {
    MatchScheme beginner(wh::assets::test::made_builtin_schemes());
    CHECK(beginner.step(wh::assets::test::made_builtin_schemes(), StepWay::DOWN, {}).empty());
    CHECK(scheme_values(beginner) == PageValues{{"scheme_name", std::string("Beginner")},
                                                {"scheme_builtin", true},
                                                {"turn_time", std::string("45 s")},
                                                {"round_time", std::string("20 min")},
                                                {"wins", std::string("2")},
                                                {"worm_select", std::string("On")},
                                                {"worm_energy", std::string("100")},
                                                {"placing_worms", std::string("Automatic")}});
}

TEST_CASE("a changed scheme is named as WA's scheme box names it, and is built in until edited", "[app]") {
    MatchScheme stepped(wh::assets::test::made_builtin_schemes());
    stepped.step_quick_option(QuickOption::WINS, StepWay::UP, StepEnds::WRAP);
    CHECK(scheme_values(stepped).at("scheme_name") == PageValue(std::string("Intermediate *")));
    CHECK(scheme_values(stepped).at("scheme_builtin") == PageValue(true));
    MatchScheme edited(wh::assets::test::made_builtin_schemes());
    edited.switch_super_weapons();
    CHECK(scheme_values(edited).at("scheme_name") == PageValue(std::string("[ User defined ]")));
    CHECK(scheme_values(edited).at("scheme_builtin") == PageValue(false));
}

TEST_CASE("an infinite turn and a round time in seconds read as such", "[app]") {
    MatchScheme scheme(wh::assets::test::made_builtin_schemes());
    for (int step = 0; step < 4; ++step) {
        scheme.step_quick_option(QuickOption::TURN_TIME, StepWay::DOWN, StepEnds::WRAP);
    }

    for (int step = 0; step < 5; ++step) {
        scheme.step_quick_option(QuickOption::ROUND_TIME, StepWay::DOWN, StepEnds::WRAP);
    }

    // From 45 s down by 30, 20 and 15; and from 20 min by 15, 10, 5 and 0.
    CHECK(shown(scheme, "turn_time") == "Infinite");
    CHECK(shown(scheme, "round_time") == "30 s");
}

TEST_CASE("the picture options show each of their pictures going round", "[app]") {
    CHECK(round_of(QuickOption::WINS, "wins", 7) == std::set<std::string>{"0", "1", "2", "3", "5", "7", "9"});
    CHECK(round_of(QuickOption::WORM_SELECT, "worm_select", 3) == std::set<std::string>{"Off", "On", "Random"});
    CHECK(round_of(QuickOption::PLACING_WORMS, "placing_worms", 2) == std::set<std::string>{"Automatic", "Manual"});
}

TEST_CASE("with no scheme to show, each of a scheme's values is empty", "[app]") {
    const PageValues none = no_scheme_values();
    CHECK(none == PageValues{{"scheme_name", std::string()},
                             {"scheme_builtin", false},
                             {"turn_time", std::string()},
                             {"round_time", std::string()},
                             {"wins", std::string()},
                             {"worm_select", std::string()},
                             {"worm_energy", std::string()},
                             {"placing_worms", std::string()}});
}

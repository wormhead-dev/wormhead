// SPDX-License-Identifier: GPL-3.0-or-later
#include <pages/scheme_rules_page.hh>

#include <wh/assets/game_files/wormhead_rules.hh>
#include <wh/game/schemes/match_scheme.hh>
#include <wh/match_setup/quick_options.hh>
#include <wh/match_setup/scheme_rules.hh>
#include <wh/menu/menu_action.hh>
#include <wh/rmlui/page_values.hh>
#include <wh/sdl/files/folders.hh>

#include <support/builtin_schemes_program.hh>

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <catch2/generators/catch_generators_range.hpp>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <format>
#include <fstream>
#include <functional>
#include <map>
#include <optional>
#include <regex>
#include <sstream>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

using wh::app::first_rule_id;
using wh::app::rule_step;
using wh::app::rule_text;
using wh::app::rules_group_chosen;
using wh::app::rules_section_chosen;
using wh::app::RuleStep;
using wh::app::scheme_rules_values;
using wh::app::scheme_tab_of;
using wh::app::scheme_tab_sections;
using wh::app::SchemeTab;
using wh::app::step_wormhead_rule;
using wh::app::WEAPONS_TAB;
using wh::app::wormhead_rule_step;
using wh::app::WORMHEAD_SECTION;
using wh::app::WORMHEAD_TAB;
using wh::app::wormhead_turn_mode_text;
using wh::app::WormheadRule;
using wh::app::WormheadRuleStep;
using wh::assets::WormheadRules;
using wh::assets::WormheadTurnMode;
using wh::game::MatchScheme;
using wh::match_setup::RULE_GROUPS;
using wh::match_setup::RuleGroup;
using wh::match_setup::SchemeRule;
using wh::match_setup::StepEnds;
using wh::match_setup::StepWay;
using wh::rmlui::PageField;
using wh::rmlui::PageFields;
using wh::rmlui::PageRows;
using wh::rmlui::PageValue;
using wh::rmlui::PageValues;

namespace {

PageValue text(std::string_view value) { return std::string(value); }

std::string field_text(const PageField& field) { return std::get<std::string>(field); }

}  // namespace

TEST_CASE("the scheme's rules show a built-in as WA's game options window shows it", "[app]") {
    const MatchScheme scheme(wh::assets::test::made_builtin_schemes());
    const PageValues values = scheme_rules_values(scheme, RuleGroup::GAME);
    CHECK(values.size() == 5 + (2 * wh::match_setup::SCHEME_RULES.size()));
    CHECK(values.at("group") == text("game"));
    CHECK(values.at("scheme_name") == text("Intermediate"));
    CHECK(values.at("back_hint") == text("Back to Match setup"));
    CHECK(values.at("wormhead_turn_mode") == text(""));
    CHECK(scheme_rules_values(scheme, RuleGroup::GAME, true).at("back_hint") == text("Back to the lobby"));
    CHECK(values.at("worm_energy") == text("100"));
    CHECK(values.at("wins") == text("2"));
    CHECK(values.at("worm_select") == text("On"));
    CHECK(values.at("placing_worms") == text("Automatic"));
    CHECK(values.at("stockpiling") == text("Off"));
    CHECK(values.at("round_time") == text("20 min"));
    CHECK(values.at("turn_time") == text("45 s"));
    CHECK(values.at("retreat_time") == text("3 s"));
    CHECK(values.at("hot_seat_delay") == text("2 s"));
    CHECK(values.at("weapon_crates") == text("40 %"));
    CHECK(values.at("health_crate_energy") == text("25 energy"));
    CHECK(values.at("objects") == text("Mines and oil drums"));
    CHECK(values.at("mine_fuse") == text("Random"));
    CHECK(values.at("object_count") == text("8"));
    CHECK(values.at("sudden_death") == text("Energy drops to 1"));
    CHECK(values.at("worm_energy_shown") == PageValue{true});
    CHECK(values.at("object_count_shown") == PageValue{true});
    CHECK(values.at("dud_mines_shown") == PageValue{true});
}

TEST_CASE("each rule's card names it and its group, says what it does and shows its value", "[app]") {
    MatchScheme scheme(wh::assets::test::made_builtin_schemes());
    scheme.step_rule(SchemeRule::TURN_TIME, StepWay::UP, StepEnds::WRAP);
    const PageValues values = scheme_rules_values(scheme, RuleGroup::GAME);
    const auto& cards = std::get<PageRows>(values.at("cards"));
    REQUIRE(cards.size() == wh::match_setup::SCHEME_RULES.size());
    for (const auto& card : cards) {
        CAPTURE(field_text(card.at("key")));
        CHECK(card.size() == 5);
        CHECK(field_text(card.at("group")).ends_with(" OPTIONS"));
        CHECK_FALSE(field_text(card.at("title")).empty());
        CHECK(field_text(card.at("help")).ends_with('.'));
        // The key is the rule's name, as its stepper sets `about`.
        CHECK(rule_step(std::format("rule:{}:up", field_text(card.at("key")))).has_value());
    }

    const auto turn_time_card =
        std::ranges::find_if(cards, [](const PageFields& card) { return field_text(card.at("key")) == "turn-time"; });
    REQUIRE(turn_time_card != cards.end());
    const PageFields& turn_time = *turn_time_card;
    CHECK(field_text(turn_time.at("group")) == "TIME OPTIONS");
    CHECK(field_text(turn_time.at("title")) == "Turn time");
    CHECK(field_text(turn_time.at("help")) == "How long each turn lasts.");
    CHECK(turn_time.at("value") == PageField{std::get<std::string>(values.at("turn_time"))});
    CHECK(field_text(turn_time.at("value")) != "45 s");
    CHECK(field_text(cards.back().at("group")) == "GENERAL OPTIONS");
}

TEST_CASE("each rule's row on the page has the name of its card, and lights its card", "[app]") {
    const auto base = wh::sdl::base_folder();
    REQUIRE(base.has_value());
    std::ifstream file(*base / "pages" / "scheme-rules.rml");
    REQUIRE(file);
    std::stringstream page;
    page << file.rdbuf();
    const std::string text = page.str();

    // A row: its name, then its stepper, which shows its key as `about`.
    const std::regex row(
        R"re(<div class="setting-text">([^<]+)</div>\n<div id="rule-([a-z-]+)" class="face stepper" focus-shows="rules\.about=([a-z-]+)")re");
    std::map<std::string, std::string, std::less<>> rows;
    for (auto found = std::sregex_iterator(text.begin(), text.end(), row); found != std::sregex_iterator(); ++found) {
        CHECK((*found)[2] == (*found)[3]);
        rows.emplace((*found)[2], (*found)[1]);
    }

    const PageValues values =
        scheme_rules_values(MatchScheme(wh::assets::test::made_builtin_schemes()), RuleGroup::GAME);
    const auto& cards = std::get<PageRows>(values.at("cards"));
    CHECK(rows.size() == cards.size());
    for (const auto& card : cards) {
        const std::string key = field_text(card.at("key"));
        CAPTURE(key);
        REQUIRE(rows.contains(key));
        CHECK(rows.at(key) == field_text(card.at("title")));
    }
}

TEST_CASE("a rule shows only while its control does", "[app]") {
    MatchScheme scheme(wh::assets::test::made_builtin_schemes());
    // Mines and oil drums, then none.
    scheme.step_rule(SchemeRule::OBJECTS, StepWay::UP, StepEnds::WRAP);
    const PageValues values = scheme_rules_values(scheme, RuleGroup::OBJECTS);
    CHECK(values.at("group") == text("objects"));
    CHECK(values.at("objects") == text("None"));
    CHECK(values.at("object_count_shown") == PageValue{false});
    CHECK(values.at("dud_mines_shown") == PageValue{false});
    CHECK(values.at("mine_fuse_shown") == PageValue{false});
    CHECK(values.at("objects_shown") == PageValue{true});
}

TEST_CASE("each rule's value reads as its control's", "[app]") {
    CHECK(rule_text(SchemeRule::TURN_TIME, -1) == "Infinite");
    CHECK(rule_text(SchemeRule::TURN_TIME, 90) == "90 s");
    CHECK(rule_text(SchemeRule::ROUND_TIME, -30) == "30 s");
    CHECK(rule_text(SchemeRule::ROUND_TIME, 0) == "0 min");
    CHECK(rule_text(SchemeRule::ROPE_RETREAT_TIME, 5) == "5 s");
    CHECK(rule_text(SchemeRule::MINE_FUSE, 2) == "2 s");
    CHECK(rule_text(SchemeRule::MINE_FUSE, 4) == "Random");
    CHECK(rule_text(SchemeRule::NO_CRATE_CHANCE, 70) == "70 %");
    CHECK(rule_text(SchemeRule::WINS, 4) == "5");
    CHECK(rule_text(SchemeRule::WORM_SELECT, 2) == "Random");
    CHECK(rule_text(SchemeRule::PLACING_WORMS, 1) == "Manual");
    CHECK(rule_text(SchemeRule::STOCKPILING, 2) == "Anti");
    CHECK(rule_text(SchemeRule::SET_NO_CRATE_CHANCE, 0) == "Automatic");
    CHECK(rule_text(SchemeRule::OBJECTS, 2) == "Oil drums");
    CHECK(rule_text(SchemeRule::SUDDEN_DEATH, 3) == "Nothing");
    CHECK(rule_text(SchemeRule::AUTOMATIC_REPLAYS, 1) == "On");
    CHECK(rule_text(SchemeRule::OBJECT_COUNT, 250) == "250");
    // 5 * rate * rate pixels a turn, as the match takes it.
    CHECK(rule_text(SchemeRule::WATER_RISE, 0) == "None");
    CHECK(rule_text(SchemeRule::WATER_RISE, 1) == "5 px a turn");
    CHECK(rule_text(SchemeRule::WATER_RISE, 2) == "20 px a turn");
    CHECK(rule_text(SchemeRule::WATER_RISE, 3) == "45 px a turn");
}

TEST_CASE("the title line's sections are the scheme's tabs, the rules' groups and the weapons, the shown one lit",
          "[app]") {
    // The last is the weapons.
    const std::size_t shown = GENERATE(Catch::Generators::range(std::size_t{0}, RULE_GROUPS.size() + 1));
    CAPTURE(shown);
    const PageValues values =
        scheme_tab_sections(shown < RULE_GROUPS.size() ? SchemeTab(RULE_GROUPS.at(shown)) : WEAPONS_TAB);
    CHECK(values.at("has_sections") == PageValue{true});
    const auto& rows = std::get<PageRows>(values.at("sections"));
    REQUIRE(rows.size() == RULE_GROUPS.size() + 1);
    std::vector<std::string> titles;
    for (std::size_t row = 0; row < rows.size(); ++row) {
        CAPTURE(row);
        titles.push_back(field_text(rows[row].at("title")));
        CHECK(rows[row].at("shown") == PageField{row == shown});
        const std::string action = field_text(rows[row].at("action"));
        if (row < RULE_GROUPS.size()) {
            CHECK(rules_group_chosen(action) == RULE_GROUPS.at(row));
        } else {
            CHECK(wh::menu::action_named(action) == wh::menu::MenuAction(wh::menu::OpenSchemeWeapons{}));
        }
    }

    CHECK(titles ==
          std::vector<std::string>{"GAME", "TIME", "CRATES", "OBJECTS", "SUDDEN DEATH", "GENERAL", "WEAPONS"});
}

TEST_CASE("a rule's stepper names the rule and the way", "[app]") {
    CHECK(rule_step("rule:worm-energy:up") == RuleStep{.rule = SchemeRule::WORM_ENERGY, .way = StepWay::UP});
    CHECK(rule_step("rule:no-crate-chance:down") ==
          RuleStep{.rule = SchemeRule::NO_CRATE_CHANCE, .way = StepWay::DOWN});
    CHECK(rule_step("rule:automatic-replays:up") ==
          RuleStep{.rule = SchemeRule::AUTOMATIC_REPLAYS, .way = StepWay::UP});
    CHECK_FALSE(rule_step("rule:worm-energy:left"));
    CHECK_FALSE(rule_step("rule:worm-energy"));
    CHECK_FALSE(rule_step("rule:fuel:up"));
    CHECK_FALSE(rule_step("scheme:turn-time:up"));
}

TEST_CASE("a group is chosen by its name", "[app]") {
    CHECK(rules_group_chosen("rules:group:sudden-death") == RuleGroup::SUDDEN_DEATH);
    CHECK(rules_group_chosen("rules:group:general") == RuleGroup::GENERAL);
    CHECK_FALSE(rules_group_chosen("rules:group:wormhead"));
    CHECK_FALSE(rules_group_chosen("rules:group:weapons"));
    CHECK_FALSE(rules_group_chosen("section:general"));
    CHECK(rules_section_chosen("rules:group:general") == wh::app::RulesSection(RuleGroup::GENERAL));
    CHECK(rules_section_chosen("rules:group:wormhead") == WORMHEAD_SECTION);
    CHECK_FALSE(rules_section_chosen("rules:group:weapons"));
    CHECK(scheme_tab_of(RuleGroup::GAME) == SchemeTab(RuleGroup::GAME));
    CHECK(scheme_tab_of(WORMHEAD_SECTION) == WORMHEAD_TAB);
}

TEST_CASE("each group's first rule names its row", "[app]") {
    CHECK(first_rule_id(RuleGroup::GAME) == "rule-worm-energy");
    CHECK(first_rule_id(RuleGroup::TIME) == "rule-round-time");
    CHECK(first_rule_id(RuleGroup::CRATES) == "rule-weapon-crates");
    CHECK(first_rule_id(RuleGroup::OBJECTS) == "rule-objects");
    CHECK(first_rule_id(RuleGroup::SUDDEN_DEATH) == "rule-sudden-death");
    CHECK(first_rule_id(RuleGroup::GENERAL) == "rule-automatic-replays");
    CHECK(first_rule_id(WORMHEAD_SECTION) == "wormhead-turn-mode");
}

TEST_CASE("the WORMHEAD tab exposes Turn mode when enabled and stays hidden when disabled", "[app]") {
    MatchScheme scheme(wh::assets::test::made_builtin_schemes());
    CHECK(wormhead_turn_mode_text(WormheadTurnMode::SEQUENTIAL) == "Sequential");
    CHECK(wormhead_turn_mode_text(WormheadTurnMode::SIMULTANEOUS) == "Simultaneous");

    const PageValues hidden = scheme_rules_values(scheme, RuleGroup::GAME, true, false);
    CHECK(hidden.at("wormhead_turn_mode") == text(""));
    CHECK(std::get<PageRows>(hidden.at("cards")).size() == wh::match_setup::SCHEME_RULES.size());

    const PageValues shown = scheme_rules_values(scheme, WORMHEAD_SECTION, false, true);
    CHECK(shown.at("group") == text("wormhead"));
    CHECK(shown.at("wormhead_turn_mode") == text("Sequential"));
    const auto& cards = std::get<PageRows>(shown.at("cards"));
    REQUIRE(cards.size() == wh::match_setup::SCHEME_RULES.size() + 1);
    const PageFields& turn_mode_card = cards.back();
    CHECK(field_text(turn_mode_card.at("key")) == "wormhead-turn-mode");
    CHECK(field_text(turn_mode_card.at("group")) == "WORMHEAD RULES");
    CHECK(field_text(turn_mode_card.at("title")) == "Turn mode");
    CHECK(field_text(turn_mode_card.at("help")).find("online WORMHEAD lobbies") != std::string::npos);
    CHECK(field_text(turn_mode_card.at("value")) == "Sequential");

    const auto tabs = scheme_tab_sections(WORMHEAD_TAB, true);
    const auto& rows = std::get<PageRows>(tabs.at("sections"));
    REQUIRE(rows.size() == RULE_GROUPS.size() + 2);
    CHECK(field_text(rows.back().at("title")) == "WORMHEAD");
    CHECK(field_text(rows.back().at("action")) == "rules:group:wormhead");
    CHECK(rows.back().at("shown") == PageField{true});
    CHECK(rows.at(RULE_GROUPS.size()).at("shown") == PageField{false});

    CHECK(wormhead_rule_step("wormhead:turn-mode:up") ==
          WormheadRuleStep{.rule = WormheadRule::TURN_MODE, .way = StepWay::UP});
    CHECK(wormhead_rule_step("wormhead:turn-mode:down") ==
          WormheadRuleStep{.rule = WormheadRule::TURN_MODE, .way = StepWay::DOWN});
    CHECK_FALSE(wormhead_rule_step("wormhead:turn-mode:left"));
    CHECK_FALSE(wormhead_rule_step("wormhead:unknown:up"));
    CHECK_FALSE(wormhead_rule_step("rule:turn-mode:up"));

    step_wormhead_rule(scheme, WormheadRule::TURN_MODE, StepWay::UP);
    CHECK(scheme.wormhead_rules().turn_mode == WormheadTurnMode::SIMULTANEOUS);
    CHECK(scheme.wormhead_rules().game_mode == wh::assets::WormheadGameMode::STANDARD);
    CHECK(scheme.wormhead_rules().turn_end == wh::assets::WormheadTurnEndPolicy::SETTLE);
    CHECK(scheme.name() == "[ User defined ]");
    const PageValues simultaneous = scheme_rules_values(scheme, WORMHEAD_SECTION, false, true);
    CHECK(simultaneous.at("wormhead_turn_mode") == text("Simultaneous"));
    CHECK(field_text(std::get<PageRows>(simultaneous.at("cards")).back().at("value")) == "Simultaneous");

    step_wormhead_rule(scheme, WormheadRule::TURN_MODE, StepWay::DOWN);
    CHECK(scheme.wormhead_rules() == WormheadRules{});

    const auto base = wh::sdl::base_folder();
    REQUIRE(base.has_value());
    std::ifstream file(*base / "pages" / "scheme-rules.rml");
    REQUIRE(file);
    std::stringstream page;
    page << file.rdbuf();
    const std::string rml = page.str();
    CHECK(
        rml.find(
            R"re(<div id="wormhead-turn-mode" class="face stepper" focus-shows="rules.about=wormhead-turn-mode")re") !=
        std::string::npos);
    CHECK(rml.find(R"re(action="wormhead:turn-mode:up")re") != std::string::npos);
    CHECK(rml.find(R"re(step-left="wormhead:turn-mode:down")re") != std::string::npos);
    CHECK(rml.find(R"re(step-right="wormhead:turn-mode:up")re") != std::string::npos);
}

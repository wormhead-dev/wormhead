// SPDX-License-Identifier: GPL-3.0-or-later
#include <pages/scheme_rules_page.hh>

#include <wh/assets/game_files/wormhead_rules.hh>
#include <wh/game/schemes/match_scheme.hh>
#include <wh/match_setup/quick_options.hh>
#include <wh/match_setup/scheme_rules.hh>
#include <wh/match_setup/wormhead_rules.hh>
#include <wh/menu/menu_action.hh>
#include <wh/rmlui/page_values.hh>
#include <wh/sdl/files/folders.hh>

#include <support/builtin_schemes_program.hh>

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <catch2/generators/catch_generators_range.hpp>

#include <algorithm>
#include <array>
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
#include <utility>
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
using wh::app::wormhead_rule_shown;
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
    CHECK(values.size() == 34 + (2 * wh::match_setup::SCHEME_RULES.size()));
    CHECK(values.at("group") == text("game"));
    CHECK(values.at("scheme_name") == text("Intermediate"));
    CHECK(values.at("back_hint") == text("Back to Match setup"));
    CHECK(values.at("wormhead_game_mode") == text(""));
    CHECK(values.at("wormhead_turn_mode") == text(""));
    CHECK(values.at("wormhead_fog_radius_shown") == PageValue{false});
    CHECK(values.at("wormhead_water_rise_shown") == PageValue{false});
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

TEST_CASE("the WORMHEAD tab has a row for a rule a match plays, and for one the scheme already holds", "[app]") {
    constexpr std::array ROWS{
        WormheadRule::TURN_MODE,           WormheadRule::TURN_END,
        WormheadRule::GAME_MODE,           WormheadRule::GHOST_WORMS,
        WormheadRule::CRATE_BEFORE_ATTACK, WormheadRule::ATTACK_FROM_ROPE,
        WormheadRule::ATTACK_TARGET,       WormheadRule::FOG_OF_WAR,
        WormheadRule::FOG_RADIUS,          WormheadRule::FOG_CELL_SIZE,
        WormheadRule::FOG_LINE_OF_SIGHT,   WormheadRule::RISING_WATER,
        WormheadRule::WATER_FIRST_TURN,    WormheadRule::WATER_INTERVAL,
        WormheadRule::WATER_RISE,
    };
    constexpr std::array SETTINGS{
        WormheadRule::FOG_RADIUS,       WormheadRule::FOG_CELL_SIZE,  WormheadRule::FOG_LINE_OF_SIGHT,
        WormheadRule::WATER_FIRST_TURN, WormheadRule::WATER_INTERVAL, WormheadRule::WATER_RISE,
    };

    // A scheme with no WORMHEAD rule shows a rule's row just when the match
    // set-up plays the rule one step from there. The settings of fog of war
    // and rising water show with their switch.
    std::vector<WormheadRule> shown;
    for (const WormheadRule rule : ROWS) {
        CAPTURE(std::to_underlying(rule));
        MatchScheme stepped(wh::assets::test::made_builtin_schemes());
        step_wormhead_rule(stepped, rule, StepWay::UP);
        const bool setting = std::ranges::contains(SETTINGS, rule);
        CHECK((stepped.wormhead_rules() == WormheadRules{}) == setting);
        const bool played = !setting && !wh::match_setup::playable_wormhead_rules(
                                            wh::match_setup::wormhead_rules_of(stepped.wormhead_rules()));
        CHECK(wormhead_rule_shown(WormheadRules{}, rule) == played);
        if (played) {
            shown.push_back(rule);
        }

        // A scheme that holds the rule has its row, so that it can be put
        // back: a rule no match plays would stay in the scheme otherwise.
        if (!setting) {
            CHECK(wormhead_rule_shown(stepped.wormhead_rules(), rule));
        }
    }

    // What this build plays: turns at once, a turn that ends at once, and
    // rising water.
    CHECK(shown == std::vector{WormheadRule::TURN_MODE, WormheadRule::TURN_END, WormheadRule::RISING_WATER});

    WormheadRules with_switches;
    with_switches.fog_of_war = wh::assets::WormheadFogOfWarRule{};
    with_switches.rising_water = wh::assets::WormheadRisingWaterRule{};
    for (const WormheadRule setting : SETTINGS) {
        CHECK(wormhead_rule_shown(with_switches, setting));
    }
}

TEST_CASE("the WORMHEAD tab exposes all scheme-level rules when enabled and stays hidden when disabled", "[app]") {
    using wh::assets::WormheadAttackTargetRule;
    using wh::assets::WormheadCrateBeforeAttack;
    using wh::assets::WormheadFogOfWarRule;
    using wh::assets::WormheadGameMode;
    using wh::assets::WormheadRisingWaterRule;
    using wh::assets::WormheadTurnEndPolicy;

    MatchScheme scheme(wh::assets::test::made_builtin_schemes());
    CHECK(wormhead_turn_mode_text(WormheadTurnMode::SEQUENTIAL) == "Sequential");
    CHECK(wormhead_turn_mode_text(WormheadTurnMode::SIMULTANEOUS) == "Simultaneous");

    const PageValues hidden = scheme_rules_values(scheme, RuleGroup::GAME, true, false);
    CHECK(hidden.at("wormhead_game_mode") == text(""));
    CHECK(hidden.at("wormhead_turn_mode") == text(""));
    CHECK(hidden.at("wormhead_turn_mode_shown") == PageValue{false});
    CHECK(hidden.at("wormhead_fog_radius_shown") == PageValue{false});
    CHECK(hidden.at("wormhead_water_first_turn_shown") == PageValue{false});
    CHECK(std::get<PageRows>(hidden.at("cards")).size() == wh::match_setup::SCHEME_RULES.size());

    const PageValues shown = scheme_rules_values(scheme, WORMHEAD_SECTION, false, true);
    CHECK(shown.at("group") == text("wormhead"));
    CHECK(shown.at("wormhead_game_mode") == text("Standard"));
    CHECK(shown.at("wormhead_turn_mode") == text("Sequential"));
    CHECK(shown.at("wormhead_turn_end") == text("Settle"));
    CHECK(shown.at("wormhead_ghost_worms") == text("Off"));
    CHECK(shown.at("wormhead_crate_before_attack") == text("Off"));
    CHECK(shown.at("wormhead_attack_from_rope") == text("Off"));
    CHECK(shown.at("wormhead_attack_target") == text("Off"));
    CHECK(shown.at("wormhead_fog_of_war") == text("Off"));
    CHECK(shown.at("wormhead_fog_radius_shown") == PageValue{false});
    CHECK(shown.at("wormhead_fog_cell_size_shown") == PageValue{false});
    CHECK(shown.at("wormhead_fog_line_of_sight_shown") == PageValue{false});
    CHECK(shown.at("wormhead_rising_water") == text("Off"));
    CHECK(shown.at("wormhead_water_first_turn_shown") == PageValue{false});
    CHECK(shown.at("wormhead_water_interval_shown") == PageValue{false});
    CHECK(shown.at("wormhead_water_rise_shown") == PageValue{false});

    // With no WORMHEAD rule in the scheme, only the rules a match plays have
    // a row and a card: Turn mode, Turn end and Rising water.
    constexpr std::array<std::string_view, 3> PLAYED{"wormhead_turn_mode", "wormhead_turn_end",
                                                     "wormhead_rising_water"};
    constexpr std::array<std::string_view, 6> NOT_PLAYED{
        "wormhead_game_mode",        "wormhead_ghost_worms",   "wormhead_crate_before_attack",
        "wormhead_attack_from_rope", "wormhead_attack_target", "wormhead_fog_of_war",
    };
    for (const std::string_view name : PLAYED) {
        CHECK(shown.at(std::format("{}_shown", name)) == PageValue{true});
    }
    for (const std::string_view name : NOT_PLAYED) {
        CHECK(shown.at(std::format("{}_shown", name)) == PageValue{false});
    }
    const std::size_t first_card = wh::match_setup::SCHEME_RULES.size();
    {
        const auto& cards = std::get<PageRows>(shown.at("cards"));
        REQUIRE(cards.size() == first_card + PLAYED.size());
        CHECK(field_text(cards.at(first_card).at("key")) == "wormhead-turn-mode");
        CHECK(field_text(cards.at(first_card).at("help")).find("online WORMHEAD lobbies") != std::string::npos);
        CHECK(field_text(cards.at(first_card + 1).at("key")) == "wormhead-turn-end");
        CHECK(field_text(cards.at(first_card + 1).at("help")).find("Settle:") != std::string::npos);
        CHECK(field_text(cards.at(first_card + 1).at("help")).find("Immediate:") != std::string::npos);
        CHECK(field_text(cards.at(first_card + 2).at("key")) == "wormhead-rising-water");
        for (std::size_t played = 0; played < PLAYED.size(); ++played) {
            CHECK(field_text(cards.at(first_card + played).at("help")).find("not playable yet") == std::string::npos);
        }
    }

    const auto tabs = scheme_tab_sections(WORMHEAD_TAB, true);
    const auto& rows = std::get<PageRows>(tabs.at("sections"));
    REQUIRE(rows.size() == RULE_GROUPS.size() + 2);
    CHECK(field_text(rows.back().at("title")) == "WORMHEAD");
    CHECK(field_text(rows.back().at("action")) == "rules:group:wormhead");
    CHECK(rows.back().at("shown") == PageField{true});
    CHECK(rows.at(RULE_GROUPS.size()).at("shown") == PageField{false});

    CHECK(wormhead_rule_step("wormhead:game-mode:up") ==
          WormheadRuleStep{.rule = WormheadRule::GAME_MODE, .way = StepWay::UP});
    CHECK(wormhead_rule_step("wormhead:turn-mode:down") ==
          WormheadRuleStep{.rule = WormheadRule::TURN_MODE, .way = StepWay::DOWN});
    CHECK(wormhead_rule_step("wormhead:turn-end:up") ==
          WormheadRuleStep{.rule = WormheadRule::TURN_END, .way = StepWay::UP});
    CHECK(wormhead_rule_step("wormhead:ghost-worms:up") ==
          WormheadRuleStep{.rule = WormheadRule::GHOST_WORMS, .way = StepWay::UP});
    CHECK(wormhead_rule_step("wormhead:crate-before-attack:up") ==
          WormheadRuleStep{.rule = WormheadRule::CRATE_BEFORE_ATTACK, .way = StepWay::UP});
    CHECK(wormhead_rule_step("wormhead:attack-from-rope:up") ==
          WormheadRuleStep{.rule = WormheadRule::ATTACK_FROM_ROPE, .way = StepWay::UP});
    CHECK(wormhead_rule_step("wormhead:attack-target:up") ==
          WormheadRuleStep{.rule = WormheadRule::ATTACK_TARGET, .way = StepWay::UP});
    CHECK(wormhead_rule_step("wormhead:fog-of-war:up") ==
          WormheadRuleStep{.rule = WormheadRule::FOG_OF_WAR, .way = StepWay::UP});
    CHECK(wormhead_rule_step("wormhead:fog-radius:up") ==
          WormheadRuleStep{.rule = WormheadRule::FOG_RADIUS, .way = StepWay::UP});
    CHECK(wormhead_rule_step("wormhead:fog-cell-size:down") ==
          WormheadRuleStep{.rule = WormheadRule::FOG_CELL_SIZE, .way = StepWay::DOWN});
    CHECK(wormhead_rule_step("wormhead:fog-line-of-sight:up") ==
          WormheadRuleStep{.rule = WormheadRule::FOG_LINE_OF_SIGHT, .way = StepWay::UP});
    CHECK(wormhead_rule_step("wormhead:rising-water:up") ==
          WormheadRuleStep{.rule = WormheadRule::RISING_WATER, .way = StepWay::UP});
    CHECK(wormhead_rule_step("wormhead:water-first-turn:up") ==
          WormheadRuleStep{.rule = WormheadRule::WATER_FIRST_TURN, .way = StepWay::UP});
    CHECK(wormhead_rule_step("wormhead:water-interval:up") ==
          WormheadRuleStep{.rule = WormheadRule::WATER_INTERVAL, .way = StepWay::UP});
    CHECK(wormhead_rule_step("wormhead:water-rise:down") ==
          WormheadRuleStep{.rule = WormheadRule::WATER_RISE, .way = StepWay::DOWN});
    CHECK_FALSE(wormhead_rule_step("wormhead:turn-mode:left"));
    CHECK_FALSE(wormhead_rule_step("wormhead:unknown:up"));
    CHECK_FALSE(wormhead_rule_step("rule:turn-mode:up"));

    // Stepping conditional sub-rules while their parent is Off is a no-op.
    step_wormhead_rule(scheme, WormheadRule::FOG_RADIUS, StepWay::UP);
    step_wormhead_rule(scheme, WormheadRule::FOG_CELL_SIZE, StepWay::UP);
    step_wormhead_rule(scheme, WormheadRule::FOG_LINE_OF_SIGHT, StepWay::UP);
    step_wormhead_rule(scheme, WormheadRule::WATER_FIRST_TURN, StepWay::UP);
    step_wormhead_rule(scheme, WormheadRule::WATER_INTERVAL, StepWay::UP);
    step_wormhead_rule(scheme, WormheadRule::WATER_RISE, StepWay::UP);
    CHECK(scheme.wormhead_rules() == WormheadRules{});

    // Step every top-level rule and sub-rule on.
    step_wormhead_rule(scheme, WormheadRule::GAME_MODE, StepWay::UP);
    step_wormhead_rule(scheme, WormheadRule::TURN_MODE, StepWay::UP);
    step_wormhead_rule(scheme, WormheadRule::TURN_END, StepWay::UP);
    step_wormhead_rule(scheme, WormheadRule::GHOST_WORMS, StepWay::UP);
    step_wormhead_rule(scheme, WormheadRule::CRATE_BEFORE_ATTACK, StepWay::UP);
    step_wormhead_rule(scheme, WormheadRule::ATTACK_FROM_ROPE, StepWay::UP);
    step_wormhead_rule(scheme, WormheadRule::ATTACK_TARGET, StepWay::UP);
    step_wormhead_rule(scheme, WormheadRule::FOG_OF_WAR, StepWay::UP);
    step_wormhead_rule(scheme, WormheadRule::FOG_RADIUS, StepWay::UP);
    step_wormhead_rule(scheme, WormheadRule::FOG_CELL_SIZE, StepWay::DOWN);
    step_wormhead_rule(scheme, WormheadRule::FOG_LINE_OF_SIGHT, StepWay::UP);
    step_wormhead_rule(scheme, WormheadRule::RISING_WATER, StepWay::UP);
    step_wormhead_rule(scheme, WormheadRule::WATER_FIRST_TURN, StepWay::UP);
    step_wormhead_rule(scheme, WormheadRule::WATER_INTERVAL, StepWay::UP);
    step_wormhead_rule(scheme, WormheadRule::WATER_RISE, StepWay::UP);

    CHECK(scheme.wormhead_rules() ==
          WormheadRules{.game_mode = WormheadGameMode::RACE,
                        .turn_mode = WormheadTurnMode::SIMULTANEOUS,
                        .turn_end = WormheadTurnEndPolicy::IMMEDIATE,
                        .ghost_worms = true,
                        .community = {.crate_before_attack = WormheadCrateBeforeAttack::ANY,
                                      .require_attack_from_rope = true,
                                      .attack_target = WormheadAttackTargetRule::LEADER},
                        .fog_of_war = WormheadFogOfWarRule{.radius = 1280, .cell_size = 4, .line_of_sight = false},
                        .rising_water = WormheadRisingWaterRule{.first_turn = 20, .interval = 2, .rise_pixels = 30}});
    CHECK(scheme.name() == "[ User defined ]");

    // A scheme that holds every rule has every row, and a card for each.
    const PageValues active = scheme_rules_values(scheme, WORMHEAD_SECTION, false, true);
    for (const std::string_view name : NOT_PLAYED) {
        CHECK(active.at(std::format("{}_shown", name)) == PageValue{true});
    }
    const PageRows cards = std::get<PageRows>(active.at("cards"));
    REQUIRE(cards.size() == first_card + 15);
    for (std::size_t i = first_card; i < cards.size(); ++i) {
        const PageFields& card = cards.at(i);
        CAPTURE(field_text(card.at("key")));
        CHECK(field_text(card.at("group")) == "WORMHEAD RULES");
        CHECK_FALSE(field_text(card.at("title")).empty());
        CHECK(field_text(card.at("help")).ends_with('.'));
        const std::string action_name = field_text(card.at("key")).substr(std::string_view("wormhead-").size());
        CHECK(wormhead_rule_step(std::format("wormhead:{}:up", action_name)).has_value());
    }
    CHECK(active.at("wormhead_game_mode") == text("Race"));
    CHECK(active.at("wormhead_turn_mode") == text("Simultaneous"));
    CHECK(active.at("wormhead_turn_end") == text("Immediate"));
    CHECK(active.at("wormhead_ghost_worms") == text("On"));
    CHECK(active.at("wormhead_crate_before_attack") == text("Any"));
    CHECK(active.at("wormhead_attack_from_rope") == text("On"));
    CHECK(active.at("wormhead_attack_target") == text("Leader (KTL)"));
    CHECK(active.at("wormhead_fog_of_war") == text("On"));
    CHECK(active.at("wormhead_fog_radius_shown") == PageValue{true});
    CHECK(active.at("wormhead_fog_radius") == text("1280 px"));
    CHECK(active.at("wormhead_fog_cell_size_shown") == PageValue{true});
    CHECK(active.at("wormhead_fog_cell_size") == text("4 px"));
    CHECK(active.at("wormhead_fog_line_of_sight_shown") == PageValue{true});
    CHECK(active.at("wormhead_fog_line_of_sight") == text("Off"));
    CHECK(active.at("wormhead_rising_water") == text("On"));
    CHECK(active.at("wormhead_water_first_turn_shown") == PageValue{true});
    CHECK(active.at("wormhead_water_first_turn") == text("20 turns"));
    CHECK(active.at("wormhead_water_interval_shown") == PageValue{true});
    CHECK(active.at("wormhead_water_interval") == text("2 turns"));
    CHECK(active.at("wormhead_water_rise_shown") == PageValue{true});
    CHECK(active.at("wormhead_water_rise") == text("30 px"));

    // Verify enum cycling and wrap-around for multi-value rules.
    step_wormhead_rule(scheme, WormheadRule::CRATE_BEFORE_ATTACK, StepWay::UP);
    CHECK(scheme.wormhead_rules().community.crate_before_attack == WormheadCrateBeforeAttack::WEAPON);
    step_wormhead_rule(scheme, WormheadRule::CRATE_BEFORE_ATTACK, StepWay::UP);
    CHECK(scheme.wormhead_rules().community.crate_before_attack == WormheadCrateBeforeAttack::HEALTH);
    step_wormhead_rule(scheme, WormheadRule::CRATE_BEFORE_ATTACK, StepWay::UP);
    CHECK(scheme.wormhead_rules().community.crate_before_attack == WormheadCrateBeforeAttack::OFF);

    step_wormhead_rule(scheme, WormheadRule::ATTACK_TARGET, StepWay::UP);
    CHECK(scheme.wormhead_rules().community.attack_target == WormheadAttackTargetRule::NOT_LAST);
    step_wormhead_rule(scheme, WormheadRule::ATTACK_TARGET, StepWay::UP);
    CHECK(scheme.wormhead_rules().community.attack_target == WormheadAttackTargetRule::OFF);

    // Turning Fog of war and Rising water off resets them to nullopt.
    step_wormhead_rule(scheme, WormheadRule::FOG_OF_WAR, StepWay::UP);
    step_wormhead_rule(scheme, WormheadRule::RISING_WATER, StepWay::UP);
    CHECK_FALSE(scheme.wormhead_rules().fog_of_war.has_value());
    CHECK_FALSE(scheme.wormhead_rules().rising_water.has_value());

    // Custom off-preset integer values step to the nearest preset cleanly.
    WormheadRules custom = scheme.wormhead_rules();
    custom.fog_of_war = WormheadFogOfWarRule{.radius = 500, .cell_size = 10, .line_of_sight = true};
    scheme.set_wormhead_rules(custom);
    step_wormhead_rule(scheme, WormheadRule::FOG_RADIUS, StepWay::UP);
    step_wormhead_rule(scheme, WormheadRule::FOG_CELL_SIZE, StepWay::DOWN);
    CHECK(scheme.wormhead_rules().fog_of_war.value().radius == 640);
    CHECK(scheme.wormhead_rules().fog_of_war.value().cell_size == 8);

    // Verify every WORMHEAD row in scheme-rules.rml matches its card.
    const auto base = wh::sdl::base_folder();
    REQUIRE(base.has_value());
    std::ifstream file(*base / "pages" / "scheme-rules.rml");
    REQUIRE(file);
    std::stringstream page;
    page << file.rdbuf();
    const std::string rml = page.str();
    const std::regex wormhead_row(
        R"re(<div class="setting-text">([^<]+)</div>\n<div id="(wormhead-[a-z-]+)" class="face stepper" focus-shows="rules\.about=(wormhead-[a-z-]+)" action="wormhead:([a-z-]+):up" action-hint="Change" step-left="wormhead:([a-z-]+):down" step-right="wormhead:([a-z-]+):up">)re");
    std::map<std::string, std::string, std::less<>> rml_rows;
    for (auto found = std::sregex_iterator(rml.begin(), rml.end(), wormhead_row); found != std::sregex_iterator();
         ++found) {
        CHECK((*found)[2] == (*found)[3]);
        CHECK((*found)[4] == (*found)[5]);
        CHECK((*found)[4] == (*found)[6]);
        CHECK((*found)[2] == std::format("wormhead-{}", (*found)[4].str()));
        rml_rows.emplace((*found)[2], (*found)[1]);
    }
    CHECK(rml_rows.size() == 15);
    for (std::size_t i = first_card; i < cards.size(); ++i) {
        const PageFields& card = cards.at(i);
        const std::string key = field_text(card.at("key"));
        CAPTURE(key);
        REQUIRE(rml_rows.contains(key));
        CHECK(rml_rows.at(key) == field_text(card.at("title")));
    }
}

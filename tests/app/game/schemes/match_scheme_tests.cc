// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/assets/game_files/scheme.hh>
#include <wh/assets/game_files/wormhead_rules.hh>
#include <wh/game/schemes/match_scheme.hh>
#include <wh/match_setup/quick_options.hh>
#include <wh/match_setup/scheme_rules.hh>
#include <wh/match_setup/scheme_weapons.hh>

#include <support/builtin_schemes_program.hh>

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <catch2/generators/catch_generators_range.hpp>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <optional>
#include <string>
#include <utility>
#include <vector>

using wh::game::MatchScheme;
using wh::game::offered_builtin_schemes;
using wh::match_setup::QuickOption;
using wh::match_setup::SchemeRule;
using wh::match_setup::StepEnds;
using wh::match_setup::StepWay;

TEST_CASE("the match scheme starts as WA's Intermediate, with its bytes", "[match-scheme]") {
    const MatchScheme scheme(wh::assets::test::made_builtin_schemes());
    CHECK(scheme.builtin() == 2);
    CHECK_FALSE(scheme.quick_options_stepped());
    CHECK(scheme.name() == "Intermediate");
    CHECK(std::ranges::equal(scheme.bytes(), wh::assets::test::made_builtin_schemes().load(2).bytes));
    CHECK(scheme.quick_option(QuickOption::TURN_TIME) == wh::assets::test::MADE_TURN_TIME);
    CHECK(scheme.quick_option(QuickOption::ROUND_TIME) == wh::assets::test::MADE_ROUND_TIME);
    CHECK(scheme.quick_option(QuickOption::WORM_ENERGY) == wh::assets::test::MADE_WORM_ENERGY);
}

TEST_CASE("the match scheme has no bytes until the game's built-ins are read", "[match-scheme]") {
    MatchScheme scheme;
    CHECK(scheme.builtin() == 2);
    CHECK(std::ranges::all_of(scheme.bytes(), [](std::uint8_t byte) { return byte == 0; }));
    scheme.read_builtin(wh::assets::test::made_builtin_schemes());
    CHECK(scheme == MatchScheme(wh::assets::test::made_builtin_schemes()));
}

TEST_CASE("a newly read game's built-ins change only a built-in whose quick options weren't stepped",
          "[match-scheme]") {
    const wh::assets::BuiltinSchemes& builtins = wh::assets::test::made_builtin_schemes();
    // The bytes a built-in had in another game.
    auto other = builtins.load(3).bytes;
    other[std::to_underlying(wh::assets::SchemeOption::TURN_TIME)] = 20;

    MatchScheme plain(3, false, other);
    plain.read_builtin(builtins);
    CHECK(std::ranges::equal(plain.bytes(), builtins.load(3).bytes));

    MatchScheme stepped(3, true, other);
    stepped.read_builtin(builtins);
    CHECK(std::ranges::equal(stepped.bytes(), other));

    MatchScheme custom(MatchScheme::CUSTOM, false, other);
    custom.read_builtin(builtins);
    CHECK(std::ranges::equal(custom.bytes(), other));
}

TEST_CASE("a lobby's scheme keeps its built-in, its bytes and whether its quick options were stepped",
          "[match-scheme]") {
    auto bytes = wh::assets::test::made_builtin_schemes().load(3).bytes;
    bytes[std::to_underlying(wh::assets::SchemeOption::TURN_TIME)] = 20;

    const MatchScheme stepped(3, true, bytes);
    CHECK(stepped.builtin() == 3);
    CHECK(stepped.quick_options_stepped());
    CHECK(stepped.name() == "Pro *");
    CHECK(std::ranges::equal(stepped.bytes(), bytes));
    CHECK(stepped.quick_option(QuickOption::TURN_TIME) == 20);

    CHECK_FALSE(MatchScheme(3, false, bytes).quick_options_stepped());
    CHECK(MatchScheme(3, false, bytes).name() == "Pro");
    CHECK(MatchScheme(MatchScheme::CUSTOM, false, bytes).name() == "[ User defined ]");
    CHECK(MatchScheme(2, false, wh::assets::test::made_builtin_schemes().load(2).bytes) ==
          MatchScheme(wh::assets::test::made_builtin_schemes()));
}

TEST_CASE("the built-ins offered are twelve named ones, each once, in the order WA exports them", "[match-scheme]") {
    const auto offered = offered_builtin_schemes();
    CHECK(std::vector<std::int32_t>(offered.begin(), offered.end()) ==
          std::vector<std::int32_t>{1, 2, 3, 15, 7, 11, 6, 14, 13, 9, 8, 16});
    for (std::size_t at = 0; at < offered.size(); ++at) {
        CHECK(wh::assets::builtin_scheme(offered[at]).export_number == at + 1);
    }
}

TEST_CASE("stepping up goes through every offered built-in by its name and comes round", "[match-scheme]") {
    MatchScheme scheme(wh::assets::test::made_builtin_schemes());
    std::vector<std::string> names{scheme.name()};
    for (std::size_t step = 1; step < offered_builtin_schemes().size(); ++step) {
        CHECK(scheme.step(wh::assets::test::made_builtin_schemes(), StepWay::UP, {}).empty());
        names.emplace_back(scheme.name());
        CHECK(
            std::ranges::equal(scheme.bytes(), wh::assets::test::made_builtin_schemes().load(scheme.builtin()).bytes));
    }

    CHECK(names == std::vector<std::string>{"Intermediate", "Pro", "Tournament", "Classic", "Retro", "Artillery",
                                            "Sudden Sinking", "Strategic", "The Darkside", "Armageddon", "Blast Zone",
                                            "Beginner"});
    CHECK(scheme.step(wh::assets::test::made_builtin_schemes(), StepWay::UP, {}).empty());
    CHECK(scheme == MatchScheme(wh::assets::test::made_builtin_schemes()));
}

TEST_CASE("stepping down from the first built-in goes round to the last", "[match-scheme]") {
    MatchScheme scheme(wh::assets::test::made_builtin_schemes());
    CHECK(scheme.step(wh::assets::test::made_builtin_schemes(), StepWay::DOWN, {}).empty());
    CHECK(scheme.name() == "Beginner");
    CHECK(scheme.step(wh::assets::test::made_builtin_schemes(), StepWay::DOWN, {}).empty());
    CHECK(scheme.name() == "Blast Zone");
    CHECK(scheme.step(wh::assets::test::made_builtin_schemes(), StepWay::UP, {}).empty());
    CHECK(scheme.name() == "Beginner");
}

TEST_CASE("a quick option steps its own byte alone, and a built-in chosen after loads its bytes again",
          "[match-scheme]") {
    MatchScheme scheme(wh::assets::test::made_builtin_schemes());
    const MatchScheme before(wh::assets::test::made_builtin_schemes());
    scheme.step_quick_option(QuickOption::TURN_TIME, StepWay::UP, StepEnds::WRAP);
    CHECK(scheme.quick_options_stepped());
    CHECK(scheme.quick_option(QuickOption::TURN_TIME) == 60);
    const auto changed = std::ranges::mismatch(scheme.bytes(), before.bytes());
    CHECK(static_cast<std::size_t>(changed.in1 - scheme.bytes().begin()) ==
          static_cast<std::size_t>(wh::assets::SchemeOption::TURN_TIME));
    CHECK(std::ranges::equal(changed.in1 + 1, scheme.bytes().end(), changed.in2 + 1, before.bytes().end()));

    scheme.step_quick_option(QuickOption::WORM_ENERGY, StepWay::DOWN, StepEnds::STOP);
    CHECK(scheme.quick_option(QuickOption::WORM_ENERGY) == 75);
    // Still the built-in, with its quick options stepped, and named so.
    CHECK(scheme.builtin() == before.builtin());
    CHECK(scheme.name() == "Intermediate *");
    CHECK(scheme.step(wh::assets::test::made_builtin_schemes(), StepWay::UP, {}).empty());
    CHECK(scheme.step(wh::assets::test::made_builtin_schemes(), StepWay::DOWN, {}).empty());
    CHECK(scheme == before);
}

TEST_CASE("a rule steps its own byte alone, as the game options window steps it", "[match-scheme]") {
    MatchScheme scheme(wh::assets::test::made_builtin_schemes());
    const MatchScheme before(wh::assets::test::made_builtin_schemes());
    scheme.step_rule(SchemeRule::RETREAT_TIME, StepWay::UP, StepEnds::WRAP);
    CHECK(wh::match_setup::shown_scheme_rule(scheme.bytes(), SchemeRule::RETREAT_TIME) == 5);
    const auto changed = std::ranges::mismatch(scheme.bytes(), before.bytes());
    CHECK(static_cast<std::size_t>(changed.in1 - scheme.bytes().begin()) ==
          wh::match_setup::rule_offset(SchemeRule::RETREAT_TIME));
    CHECK(std::ranges::equal(changed.in1 + 1, scheme.bytes().end(), changed.in2 + 1, before.bytes().end()));
    CHECK(scheme.builtin() == MatchScheme::CUSTOM);
    CHECK(scheme.name() == "[ User defined ]");
}

TEST_CASE("a weapon's value steps, and the weapon options window's switches turn, in the scheme's bytes",
          "[match-scheme]") {
    using wh::assets::SchemeSuperWeapon;
    using wh::assets::SchemeWeapon;
    using wh::match_setup::WeaponValue;
    MatchScheme scheme(wh::assets::test::made_builtin_schemes());
    const std::int32_t ammo = wh::match_setup::weapon_value(scheme.bytes(), SchemeWeapon::GRENADE, WeaponValue::AMMO);
    scheme.step_weapon(SchemeWeapon::GRENADE, WeaponValue::AMMO, StepWay::DOWN, StepEnds::WRAP);
    CHECK(wh::match_setup::weapon_value(scheme.bytes(), SchemeWeapon::GRENADE, WeaponValue::AMMO) ==
          (ammo == 0 ? wh::match_setup::INFINITE_AMMO : ammo - 1));
    scheme.step_super_weapon(SchemeSuperWeapon::FREEZE, WeaponValue::CRATES, StepWay::UP, StepEnds::WRAP);
    CHECK(wh::match_setup::super_weapon_value(scheme.bytes(), SchemeSuperWeapon::FREEZE, WeaponValue::CRATES) == 1);

    const bool team = wh::match_setup::team_weapons_allowed(scheme.bytes());
    const bool super = wh::match_setup::super_weapons_allowed(scheme.bytes());
    scheme.switch_team_weapons();
    scheme.switch_super_weapons();
    CHECK(wh::match_setup::team_weapons_allowed(scheme.bytes()) != team);
    CHECK(wh::match_setup::super_weapons_allowed(scheme.bytes()) != super);
    CHECK(scheme.builtin() == MatchScheme::CUSTOM);
    CHECK(scheme.name() == "[ User defined ]");
}

TEST_CASE("a quick option stepped back where it was still marks the built-in changed", "[match-scheme]") {
    MatchScheme scheme(wh::assets::test::made_builtin_schemes());
    scheme.step_quick_option(QuickOption::TURN_TIME, StepWay::UP, StepEnds::WRAP);
    scheme.step_quick_option(QuickOption::TURN_TIME, StepWay::DOWN, StepEnds::WRAP);
    CHECK(std::ranges::equal(scheme.bytes(), MatchScheme(wh::assets::test::made_builtin_schemes()).bytes()));
    CHECK(scheme.builtin() == MatchScheme(wh::assets::test::made_builtin_schemes()).builtin());
    CHECK(scheme.name() == "Intermediate *");
}

TEST_CASE("a user-defined scheme stays so through its quick options", "[match-scheme]") {
    MatchScheme scheme(wh::assets::test::made_builtin_schemes());
    scheme.step_quick_option(QuickOption::TURN_TIME, StepWay::UP, StepEnds::WRAP);
    scheme.switch_team_weapons();
    CHECK(scheme.name() == "[ User defined ]");
    scheme.step_quick_option(QuickOption::WINS, StepWay::UP, StepEnds::WRAP);
    CHECK(scheme.builtin() == MatchScheme::CUSTOM);
    CHECK(scheme.name() == "[ User defined ]");
}

TEST_CASE("any edit of a rule or a weapon makes the scheme user-defined, changed or not", "[match-scheme]") {
    using wh::assets::SchemeSuperWeapon;
    using wh::assets::SchemeWeapon;
    using wh::match_setup::WeaponValue;
    MatchScheme scheme(wh::assets::test::made_builtin_schemes());
    const int edit = GENERATE(range(0, 5));
    switch (edit) {
    case 0:
        // Up, then down to where it was.
        scheme.step_rule(SchemeRule::RETREAT_TIME, StepWay::UP, StepEnds::WRAP);
        scheme.step_rule(SchemeRule::RETREAT_TIME, StepWay::DOWN, StepEnds::WRAP);
        CHECK(std::ranges::equal(scheme.bytes(), MatchScheme(wh::assets::test::made_builtin_schemes()).bytes()));
        break;
    case 1:
        scheme.step_weapon(SchemeWeapon::GRENADE, WeaponValue::POWER, StepWay::UP, StepEnds::STOP);
        break;
    case 2:
        scheme.step_super_weapon(SchemeSuperWeapon::FREEZE, WeaponValue::DELAY, StepWay::UP, StepEnds::STOP);
        break;
    case 3:
        scheme.switch_team_weapons();
        break;
    default:
        scheme.switch_super_weapons();
        break;
    }

    CHECK(scheme.builtin() == MatchScheme::CUSTOM);
}

TEST_CASE("from a user-defined scheme a built-in is stepped to by the ends, and loads its bytes", "[match-scheme]") {
    MatchScheme up(wh::assets::test::made_builtin_schemes());
    up.step_rule(SchemeRule::RETREAT_TIME, StepWay::UP, StepEnds::WRAP);
    MatchScheme down = up;
    CHECK(up.step(wh::assets::test::made_builtin_schemes(), StepWay::UP, {}).empty());
    CHECK(up.name() == "Beginner");
    CHECK(std::ranges::equal(up.bytes(), wh::assets::test::made_builtin_schemes().load(up.builtin()).bytes));
    CHECK(down.step(wh::assets::test::made_builtin_schemes(), StepWay::DOWN, {}).empty());
    CHECK(down.name() == "Blast Zone");
    CHECK(std::ranges::equal(down.bytes(), wh::assets::test::made_builtin_schemes().load(down.builtin()).bytes));
}

namespace {

// A player's file of built-in `index`'s bytes, named `file`.
wh::game::UserScheme user_file(const std::string& file, std::int32_t index) {
    return {.file = file,
            .scheme = MatchScheme::from_file(file, wh::assets::test::made_builtin_schemes().load(index).bytes)};
}

wh::game::UserScheme unreadable_file(const std::string& file) {
    return {.file = file, .scheme = std::unexpected(std::string("it is cut short"))};
}

}  // namespace

TEST_CASE("a player's file is a user-defined scheme named by the file", "[match-scheme]") {
    const MatchScheme scheme =
        MatchScheme::from_file("My rules", wh::assets::test::made_builtin_schemes().load(3).bytes);
    CHECK(scheme.builtin() == MatchScheme::CUSTOM);
    CHECK(scheme.file() == "My rules");
    CHECK(scheme.name() == "My rules");
    CHECK(std::ranges::equal(scheme.bytes(), wh::assets::test::made_builtin_schemes().load(3).bytes));
    CHECK(MatchScheme(wh::assets::test::made_builtin_schemes()).file() == std::nullopt);
}

TEST_CASE("stepping goes through the built-ins, then the player's files, passing over one that can't be read",
          "[match-scheme]") {
    const std::vector<wh::game::UserScheme> files{user_file("Alpha", 3), unreadable_file("Broken"),
                                                  user_file("Zulu", 1)};
    MatchScheme scheme(wh::assets::test::made_builtin_schemes());
    // From Blast Zone, the last built-in, up is the first file.
    CHECK(scheme.step(wh::assets::test::made_builtin_schemes(), StepWay::DOWN, files).empty());
    CHECK(scheme.step(wh::assets::test::made_builtin_schemes(), StepWay::DOWN, files).empty());
    CHECK(scheme.name() == "Zulu");
    CHECK(scheme.step(wh::assets::test::made_builtin_schemes(), StepWay::DOWN, files) ==
          std::vector<std::string>{"Broken"});
    CHECK(scheme.name() == "Alpha");
    CHECK(scheme == *files[0].scheme);
    CHECK(scheme.step(wh::assets::test::made_builtin_schemes(), StepWay::DOWN, files).empty());
    CHECK(scheme.name() == "Blast Zone");
    CHECK(scheme.step(wh::assets::test::made_builtin_schemes(), StepWay::UP, files).empty());
    CHECK(scheme.step(wh::assets::test::made_builtin_schemes(), StepWay::UP, files) ==
          std::vector<std::string>{"Broken"});
    CHECK(scheme.name() == "Zulu");
    // Past the last file, round to the first built-in.
    CHECK(scheme.step(wh::assets::test::made_builtin_schemes(), StepWay::UP, files).empty());
    CHECK(scheme.name() == "Beginner");
}

TEST_CASE("a file's scheme is found among the files in any case, and one no longer there steps from the ends",
          "[match-scheme]") {
    const std::vector<wh::game::UserScheme> files{user_file("Alpha", 3), user_file("Zulu", 1)};
    MatchScheme scheme = MatchScheme::from_file("ALPHA", wh::assets::test::made_builtin_schemes().load(3).bytes);
    CHECK(scheme.step(wh::assets::test::made_builtin_schemes(), StepWay::UP, files).empty());
    CHECK(scheme.name() == "Zulu");

    MatchScheme gone = MatchScheme::from_file("Gone", wh::assets::test::made_builtin_schemes().load(3).bytes);
    MatchScheme down = gone;
    CHECK(gone.step(wh::assets::test::made_builtin_schemes(), StepWay::UP, files).empty());
    CHECK(gone.name() == "Beginner");
    CHECK(down.step(wh::assets::test::made_builtin_schemes(), StepWay::DOWN, files).empty());
    CHECK(down.name() == "Zulu");
}

TEST_CASE("with nothing but files that can't be read the built-ins are stepped through", "[match-scheme]") {
    const std::vector<wh::game::UserScheme> files{unreadable_file("A"), unreadable_file("B")};
    MatchScheme scheme(wh::assets::test::made_builtin_schemes());
    CHECK(scheme.step(wh::assets::test::made_builtin_schemes(), StepWay::DOWN, files).empty());
    CHECK(scheme.step(wh::assets::test::made_builtin_schemes(), StepWay::DOWN, files) ==
          std::vector<std::string>{"B", "A"});
    CHECK(scheme.name() == "Blast Zone");
}

TEST_CASE("a file's scheme stepped or edited is user-defined, and no longer the file's", "[match-scheme]") {
    MatchScheme stepped = MatchScheme::from_file("Mine", wh::assets::test::made_builtin_schemes().load(3).bytes);
    MatchScheme edited = stepped;
    // WA's box shows "[ User defined ]" for a stepped file, not "Mine *".
    stepped.step_quick_option(QuickOption::WINS, StepWay::UP, StepEnds::WRAP);
    CHECK(stepped.file() == std::nullopt);
    CHECK(stepped.name() == "[ User defined ]");
    edited.step_rule(SchemeRule::RETREAT_TIME, StepWay::UP, StepEnds::WRAP);
    CHECK(edited.file() == std::nullopt);
    CHECK(edited.name() == "[ User defined ]");
}

TEST_CASE("a scheme saved is its file's, and stays as it is once the file is deleted", "[match-scheme]") {
    MatchScheme scheme = MatchScheme::from_file("Old", wh::assets::test::made_builtin_schemes().load(3).bytes);
    const auto bytes = std::vector<std::uint8_t>(scheme.bytes().begin(), scheme.bytes().end());
    scheme.saved_as("Mine");
    CHECK(scheme.builtin() == MatchScheme::CUSTOM);
    CHECK(scheme.file() == "Mine");
    CHECK(scheme.named_file() == "Mine");
    CHECK(scheme.name() == "Mine");
    // Delete marks it as a step does: nothing stepped since the pick, so
    // "[ User defined ]", which a step after keeps.
    scheme.file_deleted();
    CHECK(scheme.file() == std::nullopt);
    CHECK(scheme.name() == "[ User defined ]");
    CHECK(std::ranges::equal(scheme.bytes(), bytes));
    scheme.step_quick_option(QuickOption::WINS, StepWay::UP, StepEnds::WRAP);
    CHECK(scheme.name() == "[ User defined ]");
}

TEST_CASE("a scheme stepped before it was saved keeps the saved name through steps and a delete, as WA's box does",
          "[match-scheme]") {
    // WA's Save leaves the modified flag set by the step before, so its
    // marker names the scheme no more.
    MatchScheme scheme(wh::assets::test::made_builtin_schemes());
    scheme.step_quick_option(QuickOption::WINS, StepWay::UP, StepEnds::WRAP);
    CHECK(scheme.name() == "Intermediate *");
    scheme.saved_as("Mine");
    CHECK(scheme.name() == "Mine");
    MatchScheme deleted = scheme;

    scheme.step_quick_option(QuickOption::TURN_TIME, StepWay::UP, StepEnds::WRAP);
    CHECK(scheme.file() == std::nullopt);
    CHECK(scheme.named_file() == "Mine");
    CHECK(scheme.name() == "Mine");

    deleted.file_deleted();
    CHECK(deleted.file() == std::nullopt);
    CHECK(deleted.name() == "Mine");

    // An edit of a rule, or another scheme picked, names it anew.
    scheme.step_rule(SchemeRule::RETREAT_TIME, StepWay::UP, StepEnds::WRAP);
    CHECK(scheme.name() == "[ User defined ]");
    CHECK(deleted.step(wh::assets::test::made_builtin_schemes(), StepWay::UP, {}).empty());
    CHECK(deleted.named_file() == std::nullopt);
}

TEST_CASE("a file picked and saved again under another name is named anew by its first step", "[match-scheme]") {
    MatchScheme scheme = MatchScheme::from_file("Old", wh::assets::test::made_builtin_schemes().load(3).bytes);
    scheme.saved_as("Mine");
    scheme.step_quick_option(QuickOption::WINS, StepWay::UP, StepEnds::WRAP);
    CHECK(scheme.named_file() == std::nullopt);
    CHECK(scheme.name() == "[ User defined ]");
}

TEST_CASE("a file's name shows in UTF-8", "[match-scheme]") {
#if !defined(_WIN32)
    CHECK(MatchScheme::from_file("Za\xC5\xBC\xC3\xB3\xC5\x82\xC4\x87",
                                 MatchScheme(wh::assets::test::made_builtin_schemes()).bytes())
              .name() == "Za\xC5\xBC\xC3\xB3\xC5\x82\xC4\x87");
    // Bytes the system's names don't take show as user-defined.
    CHECK(MatchScheme::from_file("\xFF", MatchScheme(wh::assets::test::made_builtin_schemes()).bytes()).name() ==
          "[ User defined ]");
#endif
}

TEST_CASE("WORMHEAD rules default empty, mark the scheme custom on change, and clear on a built-in step",
          "[match-scheme]") {
    const wh::assets::BuiltinSchemes& builtins = wh::assets::test::made_builtin_schemes();
    const wh::assets::WormheadRules simultaneous{
        .turn_mode = wh::assets::WormheadTurnMode::SIMULTANEOUS,
        .turn_end = wh::assets::WormheadTurnEndPolicy::IMMEDIATE,
    };

    MatchScheme scheme(builtins);
    CHECK_FALSE(scheme.has_wormhead_rules());
    CHECK(scheme.wormhead_rules() == wh::assets::WormheadRules{});

    // Re-applying unchanged defaults leaves a clean built-in untouched.
    scheme.set_wormhead_rules(wh::assets::WormheadRules{});
    CHECK(scheme.builtin() == 2);
    CHECK(scheme.name() == "Intermediate");

    // Changing WORMHEAD rules makes the scheme CUSTOM and unequal to default.
    scheme.set_wormhead_rules(simultaneous);
    CHECK(scheme.has_wormhead_rules());
    CHECK(scheme.wormhead_rules() == simultaneous);
    CHECK(scheme.builtin() == MatchScheme::CUSTOM);
    CHECK(scheme.name() == "[ User defined ]");
    CHECK(scheme != MatchScheme(builtins));

    // Stepping to a built-in resets WORMHEAD rules back to defaults.
    CHECK(scheme.step(builtins, StepWay::UP, {}).empty());
    CHECK(scheme.builtin() == 1);
    CHECK_FALSE(scheme.has_wormhead_rules());
    CHECK(scheme.wormhead_rules() == wh::assets::WormheadRules{});
}

TEST_CASE("WORMHEAD rules on a file or lobby scheme survive read_builtin and clear only when changed",
          "[match-scheme]") {
    const wh::assets::BuiltinSchemes& builtins = wh::assets::test::made_builtin_schemes();
    const wh::assets::WormheadRules simultaneous{.turn_mode = wh::assets::WormheadTurnMode::SIMULTANEOUS};
    const wh::assets::WormheadRules fog{
        .fog_of_war = wh::assets::WormheadFogOfWarRule{.radius = 640, .cell_size = 8, .line_of_sight = true},
    };

    MatchScheme lobby(3, false, builtins.load(3).bytes, simultaneous);
    CHECK(lobby.has_wormhead_rules());
    CHECK(lobby.wormhead_rules() == simultaneous);
    lobby.read_builtin(builtins);
    CHECK(lobby.has_wormhead_rules());
    CHECK(lobby.wormhead_rules() == simultaneous);

    MatchScheme file = MatchScheme::from_file("Sim", builtins.load(3).bytes, simultaneous);
    CHECK(file.file() == "Sim");
    CHECK(file.named_file() == "Sim");
    CHECK(file.has_wormhead_rules());
    CHECK(file.wormhead_rules() == simultaneous);

    // Setting identical rules keeps the file identity.
    file.set_wormhead_rules(simultaneous);
    CHECK(file.file() == "Sim");
    CHECK(file.name() == "Sim");

    // Changing rules clears the file identity, even when reverting to defaults.
    file.set_wormhead_rules(fog);
    CHECK(file.file() == std::nullopt);
    CHECK(file.named_file() == std::nullopt);
    CHECK(file.name() == "[ User defined ]");
    CHECK(file.wormhead_rules() == fog);

    file.saved_as("Fog");
    CHECK(file.file() == "Fog");
    CHECK(file.wormhead_rules() == fog);
    file.set_wormhead_rules(wh::assets::WormheadRules{});
    CHECK_FALSE(file.has_wormhead_rules());
    CHECK(file.file() == std::nullopt);
    CHECK(file.name() == "[ User defined ]");
}

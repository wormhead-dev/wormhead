// SPDX-License-Identifier: GPL-3.0-or-later
// The shuffle bags the setup's last pass stocks (setup/match_bags.hh): the crate
// chances cut to 100 in the settings block, the crate and small draws, and
// the weapons a crate may hold (the availability itself is tested in
// weapon_table_tests.cc).
#include <setup/match_bags.hh>

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <memory>

using namespace wh::sim;
using namespace wh::sim::setup;

namespace {

std::int32_t count_of(const ShuffleBag& bag, std::uint32_t token) {
    return static_cast<std::int32_t>(std::count(bag.entries.begin(), bag.entries.begin() + bag.remaining, token));
}

std::unique_ptr<SettingsBlock> chances(std::uint8_t weapon, std::uint8_t health, std::uint8_t utility,
                                       std::uint8_t other = 0, bool kept = false) {
    auto settings = std::make_unique<SettingsBlock>();
    settings->crate_weapon_percent = weapon;
    settings->crate_health_percent = health;
    settings->crate_utility_percent = utility;
    settings->crate_other_percent = other;
    settings->crate_other_percent_kept = kept ? 1 : 0;
    return settings;
}

// A match whose every weapon is defined, so that the general rules apply.
std::unique_ptr<MatchState> defined_match() {
    auto match = std::make_unique<MatchState>();
    for (WeaponDef& weapon : match->setup.weapons) {
        weapon.defined = 1;
    }

    return match;
}

}  // namespace

TEST_CASE("the starting bags hold the small draws and the crate kinds by percent", "[setup][bags]") {
    const auto settings = chances(50, 30, 10);
    const auto random = std::make_unique<RandomBlock>();
    fill_starting_bags(*settings, *random);
    CHECK(random->bags[0].remaining == 6);
    CHECK(count_of(random->bags[0], 0) == 5);
    CHECK(random->bags[0].entries[5] == 1);
    CHECK(settings->crate_other_percent == 10);
    CHECK(random->bags[6].remaining == 100);
    CHECK(count_of(random->bags[6], 1) == 50);
    CHECK(count_of(random->bags[6], 2) == 30);
    CHECK(count_of(random->bags[6], 4) == 10);
    CHECK(count_of(random->bags[6], 0) == 10);
    CHECK(random->bags[2].remaining == 2);
    CHECK(random->bags[2].entries[1] == 1);
    CHECK(random->bags[8].remaining == 4);
    CHECK(random->bags[8].entries[3] == 3);
}

TEST_CASE("the crate chances are cut to 100 in turn, in the settings block", "[setup][bags]") {
    const auto random = std::make_unique<RandomBlock>();
    auto settings = chances(120, 30, 10, 5);
    fill_starting_bags(*settings, *random);
    CHECK(settings->crate_weapon_percent == 100);
    CHECK(settings->crate_health_percent == 0);
    CHECK(settings->crate_utility_percent == 0);
    CHECK(settings->crate_other_percent == 0);
    settings = chances(60, 50, 10);
    fill_starting_bags(*settings, *std::make_unique<RandomBlock>());
    CHECK(settings->crate_health_percent == 40);
    CHECK(settings->crate_utility_percent == 0);
    settings = chances(60, 30, 20);
    fill_starting_bags(*settings, *std::make_unique<RandomBlock>());
    CHECK(settings->crate_utility_percent == 10);
    CHECK(settings->crate_other_percent == 0);
}

TEST_CASE("a kept fourth chance stays when it fits and is dropped when it does not", "[setup][bags]") {
    auto settings = chances(50, 30, 10, 10, true);
    fill_starting_bags(*settings, *std::make_unique<RandomBlock>());
    CHECK(settings->crate_other_percent == 10);
    settings = chances(50, 30, 10, 11, true);
    fill_starting_bags(*settings, *std::make_unique<RandomBlock>());
    CHECK(settings->crate_other_percent == 0);
}

TEST_CASE("a run that would overfill a bag is left out whole", "[setup][bags]") {
    const auto settings = chances(0, 0, 0);
    const auto random = std::make_unique<RandomBlock>();
    random->bags[0].remaining = 96;
    fill_starting_bags(*settings, *random);
    CHECK(random->bags[0].remaining == 97);
    CHECK(random->bags[0].entries[96] == 1);
    CHECK(random->bags[6].remaining == 100);
    CHECK(count_of(random->bags[6], 0) == 100);
}

TEST_CASE("the weapon bag counts a cleared weapon as available only below logic 77", "[setup][bags]") {
    const auto settings = std::make_unique<SettingsBlock>();
    auto match = defined_match();
    settings->logic_version = 76;
    fill_weapon_bag(*settings, *match);
    const ShuffleBag& older = match->data.random.bags[4];
    // Every kind but the Invisibility; the super weapons answer -1.
    CHECK(older.remaining == 69);
    CHECK(count_of(older, 19) == 1);
    CHECK(count_of(older, 66) == 0);
    match = defined_match();
    settings->logic_version = 77;
    fill_weapon_bag(*settings, *match);
    const ShuffleBag& newer = match->data.random.bags[4];
    CHECK(count_of(newer, 19) == 0);
    CHECK(count_of(newer, 1) == 1);
    CHECK(newer.remaining == 69 - 18);
}

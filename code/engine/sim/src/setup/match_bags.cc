// SPDX-License-Identifier: GPL-3.0-or-later
#include <setup/match_bags.hh>

#include <wh/sim/setup/weapon_table.hh>

#include <cstddef>
#include <cstdint>

namespace wh::sim::setup {

namespace {

// A bag holds 100 tokens; a run that would not fit is left out whole, and so
// is an empty run (the check before each push: remaining + count above 100).
void push_run(ShuffleBag& bag, std::uint32_t token, std::int32_t count) {
    if (count <= 0 || bag.remaining + count > static_cast<std::int32_t>(bag.entries.size())) {
        return;
    }

    for (std::int32_t index = 0; index < count; ++index) {
        bag.entries[static_cast<std::size_t>(bag.remaining++)] = token;
    }
}

// Each chance takes what it can of the 100 in turn, and the fourth takes the
// rest unless SettingsBlock::crate_other_percent_kept keeps its own (then it is
// dropped when it does not fit).
void cut_crate_chances(SettingsBlock& settings) {
    std::int32_t rest = 100 - settings.crate_weapon_percent;
    if (rest < 0) {
        settings.crate_weapon_percent = 100;
        settings.crate_health_percent = 0;
        settings.crate_utility_percent = 0;
        rest = 0;
    } else if (rest -= settings.crate_health_percent; rest < 0) {
        settings.crate_health_percent = static_cast<std::uint8_t>(settings.crate_health_percent + rest);
        settings.crate_utility_percent = 0;
        rest = 0;
    } else if (rest -= settings.crate_utility_percent; rest < 0) {
        settings.crate_utility_percent = static_cast<std::uint8_t>(settings.crate_utility_percent + rest);
        rest = 0;
    }

    if (settings.crate_other_percent_kept == 0) {
        settings.crate_other_percent = static_cast<std::uint8_t>(rest);
    } else if (settings.crate_other_percent > rest) {
        settings.crate_other_percent = 0;
    }
}

}  // namespace

void fill_starting_bags(SettingsBlock& settings, RandomBlock& random) {
    push_run(random.bags[0], 0, 5);
    push_run(random.bags[0], 1, 1);
    cut_crate_chances(settings);
    push_run(random.bags[6], 1, settings.crate_weapon_percent);
    push_run(random.bags[6], 2, settings.crate_health_percent);
    push_run(random.bags[6], 4, settings.crate_utility_percent);
    push_run(random.bags[6], 0, settings.crate_other_percent);
    push_run(random.bags[2], 0, 1);
    push_run(random.bags[2], 1, 1);

    for (std::uint32_t token = 0; token < 4; ++token) {
        push_run(random.bags[8], token, 1);
    }
}

void fill_weapon_bag(const SettingsBlock& settings, MatchState& match) {
    for (std::int32_t weapon = 1; weapon < static_cast<std::int32_t>(WEAPON_COUNT); ++weapon) {
        const WeaponAvailability availability = weapon_availability(settings, match, weapon);
        const bool available = Rules{settings.logic_version}.weapon_bag_only_available()
                                   ? availability == WeaponAvailability::AVAILABLE
                                   : availability != WeaponAvailability::WITHHELD;
        if (available) {
            push_run(match.data.random.bags[4], static_cast<std::uint32_t>(weapon), 1);
        }
    }
}

}  // namespace wh::sim::setup

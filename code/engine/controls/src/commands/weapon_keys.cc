// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/controls/commands/weapon_keys.hh>

#include <commands/match_view.hh>
#include <commands/producers.hh>

#include <wh/sim/messages/weapon_choice.hh>
#include <wh/sim/messages/weapon_setting.hh>

#include <array>
#include <cstddef>
#include <utility>

namespace wh::controls {

namespace {

constexpr std::int32_t WEAPON_GROUPS = 13;
// The kinds after the Select Worm's neighbours that no group cycles to: the
// utilities from 67.
constexpr std::int32_t FIRST_UNGROUPED_KIND = 67;
// The fuse runs 1..5 seconds, or 1..9 with the scheme's long fuses, and from
// 0 when the playback's emulation bucket is 27 or more; the count likewise to 9
// or 10.
constexpr std::int32_t SHORT_FUSE_LAST = 5;
constexpr std::int32_t LONG_FUSE_LAST = 9;
constexpr std::int8_t ZERO_FUSE_BUCKET = 27;

[[nodiscard]] Action offset(Action first, std::int32_t index) {
    return static_cast<Action>(std::to_underlying(first) + index);
}

// A worm's fuse as the keys give it: the 0 key's -1 is kept as 0xFF from
// rules 32 on (message SET_FUSE, set_fuse).
constexpr std::int32_t KEPT_ZERO_FUSE = 0xFF;

[[nodiscard]] std::int32_t fuse_value(std::int32_t kept) { return kept == KEPT_ZERO_FUSE ? -1 : kept; }

// The value after `value` among the keys' `first` to `last`, the first after
// the last and for a value none of the keys gives.
[[nodiscard]] std::int32_t next_setting(std::int32_t value, std::int32_t first, std::int32_t last) {
    return value >= first && value < last ? value + 1 : first;
}

// The kinds of a group the team can use now, in kind order.
[[nodiscard]] std::size_t collect_group(const sim::MatchState& match, std::int32_t team, std::int32_t group,
                                        std::array<sim::Weapon, sim::WEAPON_COUNT>& kinds) {
    std::size_t count = 0;

    for (std::int32_t kind = 1; kind < static_cast<std::int32_t>(sim::WEAPON_COUNT); ++kind) {
        if (available_ammo(match, team, sim::weapon_kind(kind)) != 0 &&
            match.setup.weapons[static_cast<std::size_t>(kind)].hotkey_group == group && kind < FIRST_UNGROUPED_KIND) {
            kinds[count++] = sim::weapon_kind(kind);
        }
    }

    return count;
}

}  // namespace

sim::Weapon group_key_pick(const sim::MatchState& match, std::int32_t team, std::int32_t group, sim::Weapon held) {
    std::array<sim::Weapon, sim::WEAPON_COUNT> kinds{};
    const std::size_t count = collect_group(match, team, group, kinds);
    if (count == 0) {
        return sim::Weapon::NONE;
    }

    // The one after the weapon in hand, or the first.
    std::size_t next = 0;

    for (std::size_t index = 0; index < count; ++index) {
        if (kinds[index] == held) {
            next = (index + 1) % count;
        }
    }

    return kinds[next];
}

void select_weapon(ProduceContext& context, const sim::Team& team, sim::Weapon weapon) {
    context.push(sim::SelectWeapon{.team = team.block.team, .worm = team.block.worm, .weapon = weapon, .announce = 1});
}

// WA.exe also returns while the team's shot walks, which its one caller never
// reaches.
void produce_weapon_keys(ProduceContext& context, const sim::Team& team) {
    const sim::TeamBlock& block = team.block;
    const sim::WormRecord* record = worm_record(context.match, block.team, block.worm);
    if (block.ammo_owed != 0 || record->turn_running != 0 || block.detonators_out != 0) {
        return;
    }

    for (std::int32_t group = 0; group < WEAPON_GROUPS; ++group) {
        if (!context.pressed_once(offset(Action::WEAPON_GROUP_0, group))) {
            continue;
        }

        if (const sim::Weapon picked = group_key_pick(context.match, block.team, group, block.weapon);
            picked != sim::Weapon::NONE) {
            select_weapon(context, team, picked);
        }
    }

    const sim::Settings& settings = context.match.settings;
    const sim::WeaponTraits& traits = team.transient.weapon_traits;
    const bool zero_allowed = settings.emulation_bucket >= ZERO_FUSE_BUCKET;
    // WEAPON_SETTING_NEXT and BOUNCE_TOGGLE (wh-controls's own; WA's keys leave
    // them unbound) step from the worm's settings.
    const auto worm = [&context, &block] { return find_worm(context.match, block.team, block.worm); };

    if (traits.shows_fuse != 0) {
        const std::int32_t first = settings.long_fuses && zero_allowed ? 0 : 1;
        const std::int32_t last = settings.long_fuses ? LONG_FUSE_LAST : SHORT_FUSE_LAST;

        // The value is the fuse less one second; the 0 key gives -1.
        for (std::int32_t value = first - 1; value < last; ++value) {
            if (context.pressed_once(offset(Action::WEAPON_SETTING_0, value + 1))) {
                context.push(sim::SetFuse{.team = block.team, .worm = block.worm, .value = value});
            }
        }

        if (const sim::Worm* const held = context.pressed_once(Action::WEAPON_SETTING_NEXT) ? worm() : nullptr) {
            context.push(
                sim::SetFuse{.team = block.team,
                             .worm = block.worm,
                             .value = next_setting(fuse_value(held->block.fuse_setting), first - 1, last - 1)});
        }
    } else if (traits.aims_at_target != 0) {
        // This trait also says the weapon takes a count.
        const std::int32_t last = settings.long_fuses ? LONG_FUSE_LAST + (zero_allowed ? 1 : 0) : SHORT_FUSE_LAST;
        for (std::int32_t value = 1; value <= last; ++value) {
            if (context.pressed_once(offset(Action::WEAPON_SETTING_0, value))) {
                context.push(sim::SetCount{.team = block.team, .worm = block.worm, .value = value});
            }
        }

        if (const sim::Worm* const held = context.pressed_once(Action::WEAPON_SETTING_NEXT) ? worm() : nullptr) {
            context.push(sim::SetCount{
                .team = block.team, .worm = block.worm, .value = next_setting(held->block.count_setting, 1, last)});
        }
    }

    if (traits.shows_bounce != 0) {
        if (context.pressed_once(Action::BOUNCE_LOW)) {
            context.push(
                sim::SetBounce{.team = block.team, .worm = block.worm, .value = std::to_underlying(sim::Bounce::LOW)});
        } else if (context.pressed_once(Action::BOUNCE_HIGH)) {
            context.push(
                sim::SetBounce{.team = block.team, .worm = block.worm, .value = std::to_underlying(sim::Bounce::HIGH)});
        } else if (const sim::Worm* const held = context.pressed_once(Action::BOUNCE_TOGGLE) ? worm() : nullptr) {
            const sim::Bounce toggled =
                held->block.bounce_setting == sim::Bounce::LOW ? sim::Bounce::HIGH : sim::Bounce::LOW;
            context.push(sim::SetBounce{.team = block.team, .worm = block.worm, .value = std::to_underlying(toggled)});
        }
    }
}

}  // namespace wh::controls

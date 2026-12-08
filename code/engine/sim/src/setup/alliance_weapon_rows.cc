// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/sim/setup/alliance_weapon_rows.hh>

#include <setup/scheme_tables_data.hh>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <variant>

namespace wh::sim::setup {

namespace {

constexpr std::size_t KINDS = 71;
constexpr std::size_t ROW_KINDS = 68;  // the per-team passes walk kinds 1..67

// The scheme's weapons and super weapons: four bytes each, the ammunition
// first and the delay third.
constexpr std::size_t WEAPON_AMMO = 0x24;
constexpr std::size_t WEAPON_DELAY = 0x26;
constexpr std::size_t SUPER_AMMO = 0xD8;
constexpr std::size_t SUPER_DELAY = 0xDA;
constexpr std::uint8_t UNLIMITED = 10;
constexpr std::size_t STOCKPILING = 0x08;
constexpr std::size_t TEAM_WEAPONS = 0x22;

using scheme_tables::Reading;
using scheme_tables::WeaponSlot;

const WeaponSlot& slot_of(std::size_t kind) { return scheme_tables::weapon_slots()[kind]; }

std::int16_t signed_byte(std::uint8_t byte) { return static_cast<std::int8_t>(byte); }

// The built-in schemes whose resource the rows read again.
std::optional<std::span<const std::uint8_t>> builtin_body(const MatchRequest& request) {
    constexpr std::array<std::int8_t, 11> READ_AGAIN{1, 2, 3, 6, 8, 9, 13, 14, 15, 16, 17};

    if (std::ranges::find(READ_AGAIN, request.builtin_scheme) == READ_AGAIN.end() ||
        request.builtin_resource.size() <= 5) {
        return std::nullopt;
    }

    return std::span(request.builtin_resource).subspan(5);
}

// The delays every alliance starts with.
std::array<std::int16_t, KINDS> scheme_delays(const PreMatch& match,
                                              std::optional<std::span<const std::uint8_t>> body) {
    const Rules rules{match.settings.logic_version};
    std::array<std::int16_t, KINDS> delays{};

    for (std::size_t kind = 1; kind < KINDS; ++kind) {
        const WeaponSlot& slot = slot_of(kind);
        const std::int16_t delay = signed_byte(match.scheme[WEAPON_DELAY + std::size_t{4} * slot.index]);
        std::int16_t value = 0;
        switch (slot.reading) {
        case Reading::WEAPON:
        case Reading::DELAY_ONLY:
            value = delay;
            break;
        case Reading::UTILITY:
        case Reading::FROM_92:
            value = rules.utility_delays_read() ? delay : 0;
            break;
        case Reading::FROM_420:
            value = rules.late_weapon_delays_read() ? delay : 0;
            break;
        case Reading::SUPER_WEAPON:
            value = signed_byte(match.scheme[SUPER_DELAY + std::size_t{4} * slot.index]);
            break;
        default:  // Reading::NONE, NOT_STOCKED, NOT_IN_SCHEME
            break;
        }

        if (rules.negative_scheme_delays_lowered() && value < 0) {
            --value;
        }

        delays[kind] = value;
    }

    if (!rules.scales_delay_read()) {
        delays[41] = 0;
    }

    if (body) {
        for (std::size_t kind = 1; kind < ROW_KINDS; ++kind) {
            const WeaponSlot& slot = slot_of(kind);
            std::uint8_t override = 0;
            if (slot.reading == Reading::UTILITY) {
                override = (*body)[WEAPON_DELAY + std::size_t{4} * slot.index];
            } else if (slot.reading == Reading::SUPER_WEAPON) {
                override = (*body)[SUPER_DELAY + std::size_t{4} * slot.index];
            }

            if (override != 0) {
                delays[kind] = signed_byte(override);
            }
        }
    }

    return delays;
}

void add(std::int16_t& ammo, std::uint8_t delta) {
    ammo = delta == UNLIMITED ? std::int16_t{-1} : static_cast<std::int16_t>(ammo + signed_byte(delta));
}

// One team's alliance ammunition from the scheme, then from the built-in
// scheme's resource.
void add_scheme_ammo(std::array<std::int16_t, KINDS>& ammo, const MatchRequest& request, const PreMatch& match,
                     std::optional<std::span<const std::uint8_t>> body) {
    for (std::size_t kind = 1; kind < ROW_KINDS; ++kind) {
        const WeaponSlot& slot = slot_of(kind);
        switch (slot.reading) {
        case Reading::DELAY_ONLY:
            break;
        case Reading::NONE:
            ammo[kind] = -1;
            break;
        case Reading::SUPER_WEAPON:
            add(ammo[kind], match.scheme[SUPER_AMMO + std::size_t{4} * slot.index]);
            break;
        default:
            if (ammo[kind] != -1) {
                add(ammo[kind], match.scheme[WEAPON_AMMO + std::size_t{4} * slot.index]);
            }

            break;
        }
    }

    if (!body) {
        return;
    }

    for (std::size_t kind = 1; kind < ROW_KINDS; ++kind) {
        if (ammo[kind] == -1) {
            continue;
        }

        const WeaponSlot& slot = slot_of(kind);
        std::optional<std::uint8_t> extra;
        if ((slot.reading == Reading::DELAY_ONLY && request.builtin_scheme == 17) || slot.reading == Reading::UTILITY) {
            extra = (*body)[WEAPON_AMMO + std::size_t{4} * slot.index];
        } else if (slot.reading == Reading::SUPER_WEAPON) {
            extra = (*body)[SUPER_AMMO + std::size_t{4} * slot.index];
        }

        if (!extra) {
            continue;
        }

        ammo[kind] =
            *extra == UNLIMITED ? std::int16_t{-2} : static_cast<std::int16_t>(ammo[kind] + signed_byte(*extra));
    }
}

std::array<std::uint8_t, 17> name_field(const TeamChoice::Name& name) {
    std::array<std::uint8_t, 17> field{};
    std::visit([&](const auto& form) { std::copy_n(form.begin(), std::min(form.size(), field.size()), field.begin()); },
               name);
    return field;
}

// The first team slot whose name equals `name` up
// to its terminator, as strcmp compares them.
const TeamChoice* team_named(const MatchRequest& request, std::span<const std::uint8_t, 17> name) {
    const auto text = [](std::span<const std::uint8_t> field) {
        return field.first(static_cast<std::size_t>(std::ranges::find(field, std::uint8_t{0}) - field.begin()));
    };
    const auto wanted = text(name);

    for (const auto& team : request.teams) {
        if (!team) {
            continue;
        }

        const auto field = name_field(team->name);
        if (std::ranges::equal(text(field), wanted)) {
            return &*team;
        }
    }

    return nullptr;
}

}  // namespace

void rebuild_alliance_weapon_rows(const MatchRequest& request, PreMatch& match) {
    SettingsBlock& settings = match.settings;
    const auto body = builtin_body(request);
    const std::array<std::int16_t, KINDS> delays = scheme_delays(match, body);
    for (AllianceRow& row : settings.alliances) {
        row.delays = delays;
    }

    for (std::size_t alliance = 0; alliance < settings.alliance_count; ++alliance) {
        for (std::size_t kind = 0; kind < KINDS; ++kind) {
            settings.alliances[alliance].ammo[kind] = static_cast<std::int16_t>(
                match.stocked_weapons[alliance][2 * kind] | match.stocked_weapons[alliance][2 * kind + 1] << 8);
        }
    }

    // The teams in roster order.
    const std::int8_t carry = settings.teams_stock_alliance;
    const std::uint8_t stock_mode = match.scheme[STOCKPILING];
    std::array<std::int32_t, 6> teams_seen{};
    const Rules rules{settings.logic_version};

    for (std::size_t team = 0; team < settings.team_count; ++team) {
        const RosterRecord& record = settings.roster[team];
        if (record.passive != 0) {
            continue;
        }

        const auto alliance = static_cast<std::size_t>(record.alliance);
        AllianceRow& row = settings.alliances[alliance];

        if (carry < 0 && stock_mode == 0) {
            row.ammo.fill(0);
        }

        if (stock_mode == 2 && match.earlier_games != 0) {
            continue;
        }

        if (carry != 0 || teams_seen[alliance] == 0) {
            add_scheme_ammo(row.ammo, request, match, body);
        }

        // The team weapon (scheme byte 0x22 = 1).
        if (match.scheme[TEAM_WEAPONS] == 1) {
            if (const TeamChoice* named = team_named(request, record.name)) {
                const auto weapon = static_cast<std::uint32_t>(std::int32_t{named->team_weapon});
                const bool first = teams_seen[alliance] == row.opening_team;
                if ((!rules.team_weapon_to_opening_team() || carry < 0 || first) && weapon < 8) {
                    const scheme_tables::TeamWeaponBonus& bonus = scheme_tables::team_weapon_bonuses()[weapon];
                    const std::int32_t amount = rules.team_weapon_second_amount() ? bonus.from : bonus.before;
                    std::int16_t& ammo = row.ammo[ids::weapon_index(bonus.kind)];
                    ammo = static_cast<std::int16_t>(ammo + amount);
                }
            }
        }

        ++teams_seen[alliance];
    }

    ++match.earlier_games;
}

}  // namespace wh::sim::setup

// SPDX-License-Identifier: GPL-3.0-or-later
#include <commands/match_view.hh>

#include <wh/sim/state/round_gate.hh>
#include <wh/sim/teams/cursor_view.hh>

#include <algorithm>
#include <cstddef>
#include <span>
#include <utility>
#include <variant>

namespace wh::controls {

namespace {

constexpr std::int32_t WORM_SLOTS = 8;

}  // namespace

bool player_in_alliance(const sim::MatchState& match, std::int32_t player, std::int32_t alliance) {
    const sim::Settings& settings = match.settings;
    const std::size_t teams = std::min<std::size_t>(settings.team_count, settings.roster.size());
    for (std::size_t index = 0; index < teams; ++index) {
        if (settings.roster[index].alliance == alliance && settings.roster[index].player == player) {
            return true;
        }
    }

    return false;
}

bool has_two_living_worms(const sim::MatchState& match, std::int32_t team) {
    const sim::TeamRecord& record = match.data.teams.teams[static_cast<std::size_t>(team - 1)];
    const auto worms =
        std::span(record.worms).first(static_cast<std::size_t>(std::clamp(record.worm_count, 0, WORM_SLOTS)));
    return std::ranges::count_if(worms, [](const sim::WormRecord& worm) { return worm.health > 0; }) > 1;
}

const sim::WormRecord* worm_record(const sim::MatchState& match, std::int32_t team, std::int32_t worm) {
    const auto& teams = match.data.teams.teams;
    if (team < 1 || team > static_cast<std::int32_t>(teams.size()) || worm < 1 || worm > WORM_SLOTS) {
        return nullptr;
    }

    return &teams[static_cast<std::size_t>(team - 1)].worms[static_cast<std::size_t>(worm - 1)];
}

sim::ObjectId find_worm_id(const sim::MatchState& match, std::int32_t team, std::int32_t worm) {
    const sim::StreamKeys wanted{.first = static_cast<std::uint8_t>(16 * team + worm),
                                 .second = static_cast<std::uint8_t>(std::to_underlying(sim::RegistryKind::WORM))};
    sim::ObjectId found = sim::NO_OBJECT;

    for (const auto& node : match.objects) {
        const auto* object = std::get_if<sim::Worm>(&node.kind);
        if (!node.removed && object != nullptr && object->keys == wanted) {
            found = node.id;
        }
    }

    return found;
}

bool keep_girder_in_view(const sim::MatchState& match, const sim::Team& team, Cursor& cursor) {
    const sim::Weapon kind = team.block.weapon;
    if (kind != sim::Weapon::GIRDER && kind != sim::Weapon::BRIDGEKIT) {
        return true;
    }

    const auto limits = sim::girder_cursor_limits(match, team);
    if (!limits) {
        return false;
    }

    const sim::CursorPoint moved = sim::kept_in_view(*limits, {.x = cursor.x, .y = cursor.y});
    cursor.x = moved.x;
    cursor.y = moved.y;
    return true;
}

const sim::Worm* find_worm(const sim::MatchState& match, std::int32_t team, std::int32_t worm) {
    const sim::ObjectId id = find_worm_id(match, team, worm);
    return id == sim::NO_OBJECT ? nullptr : &match.objects.get<sim::Worm>(id);
}

std::int32_t alliance_of(const sim::MatchState& match, std::int32_t team) {
    const sim::TeamRegion& teams = match.data.teams;
    const auto index = static_cast<std::size_t>(team);
    return index < teams.teams.size() ? teams.teams[index].previous_alliance_group : teams.last_team_alliance_group;
}

std::int32_t available_ammo(const sim::MatchState& match, std::int32_t team, sim::Weapon weapon) {
    const sim::AllianceInventory& inventory =
        match.data.teams.inventories[static_cast<std::size_t>(alliance_of(match, team))];
    const std::size_t index = ids::weapon_index(weapon);
    const sim::Rules rules{match.setup.weapon_rules_version};
    if (inventory.flags[index] != 0 && (match.data.teams.worm_awaiting_spawn == 0 ||
                                        (rules.delays_hold_while_placing() && weapon != sim::Weapon::TELEPORT))) {
        return 0;
    }

    if (rules.select_worm_needs_two() && weapon == sim::Weapon::SELECT_WORM && !has_two_living_worms(match, team)) {
        return 0;
    }

    return sim::weapon_counts(match, static_cast<std::uint32_t>(team))[index];
}

}  // namespace wh::controls

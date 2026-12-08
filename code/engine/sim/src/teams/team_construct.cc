// SPDX-License-Identifier: GPL-3.0-or-later
#include <teams/team_construct.hh>

#include <worms/worm_construct.hh>

#include <wh/math/wrapping.hh>

#include <cstddef>
#include <utility>

namespace wh::sim {

namespace {

constexpr std::int32_t WORM_BAG_SIZE = 100;
// By the rules a team's bag starts with all eight worm slots (logic
// versions 77 to 92); from 93 each worm joins it as it is built.
constexpr std::int32_t BAG_SLOTS = 8;

// It up to its worms: the object is cleared before it.
Team team_object(const SettingsBlock& settings, std::int32_t team) {
    const RosterRecord& roster = settings.roster[static_cast<std::size_t>(team - 1)];
    Team object{};
    object.keys = {.first = static_cast<std::uint8_t>(team),
                   .second = static_cast<std::uint8_t>(std::to_underlying(RegistryKind::TEAM))};
    object.block.team = team;
    object.block.player = roster.player;
    object.block.speech_bank = roster.speech_bank;

    if (Rules{settings.logic_version}.team_bag_starts_full()) {
        for (std::int32_t slot = 1; slot <= BAG_SLOTS; ++slot) {
            append_to_worm_bag(object.block, slot);
        }
    }

    // After its worms: of what the stream carries, only the cursor's way is
    // not zero.
    object.unhashed.cursor_way = 1;
    return object;
}

}  // namespace

void append_to_worm_bag(TeamBlock& team, std::int32_t slot) {
    if (math::wrapping_add(team.worm_bag_count, 1) > WORM_BAG_SIZE) {
        return;
    }

    team.worm_bag[static_cast<std::size_t>(team.worm_bag_count)] = slot;
    ++team.worm_bag_count;
}

std::expected<void, setup::SetupStop> construct_teams(MatchStage& stage, ObjectId manager,
                                                      const SettingsBlock& settings) {
    MatchState& match = stage.context();

    for (std::int32_t team = 1; team <= settings.team_count; ++team) {
        const ObjectId object = match.objects.add(manager, team_object(settings, team));
        const RosterRecord& roster = settings.roster[static_cast<std::size_t>(team - 1)];
        for (std::int32_t slot = 1; slot <= roster.worm_count; ++slot) {
            const auto worm = construct_worm(stage, object, settings, team, slot);
            if (!worm) {
                return std::unexpected(worm.error());
            }

            // The worm's kept weapon is cleared after it.
            match.data.teams.teams[static_cast<std::size_t>(team - 1)]
                .worms[static_cast<std::size_t>(slot - 1)]
                .kept_weapon = 0;
        }
    }

    return {};
}

}  // namespace wh::sim

// SPDX-License-Identifier: GPL-3.0-or-later
// A small match for unit tests: the manager, the landscape entity, and teams
// of worms with their records and roster entries, keyed as WA.exe keys them.
// Entities have no collision shapes and no gravity, so they stay where a test
// puts them unless it gives them speed.
#pragma once

#include <match/handlers.hh>
#include <match/registry.hh>

#include <wh/sim/match.hh>

#include <support/event_log.hh>

#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <variant>
#include <vector>

namespace wh::sim::testing {

class TestMatch {
public:
    // One team per entry, with that many worms; each team its own alliance.
    TestMatch(std::initializer_list<int> worms_per_team) {
        state.settings.logic_version = 400;
        state.data.frame.movement_speed = 1;
        state.data.frame.lowest_spawn_y = 1000;
        state.data.frame.water_level = 900;
        state.data.handles.capacity = HANDLE_SLOTS;
        root = state.objects.add_root(Manager{});
        LandscapeEntity land{};
        land.keys = {.first = 0, .second = static_cast<std::uint8_t>(RegistryKind::LANDSCAPE)};
        land.entity.block.layer = Layer::LANDSCAPE;
        land.entity.block.shape = 1;
        landscape = state.objects.add(root, land);
        enter_world(landscape, 1);
        state.settings.team_count = static_cast<std::uint8_t>(worms_per_team.size());
        state.settings.alliance_count = static_cast<std::uint8_t>(worms_per_team.size());
        state.data.teams.team_count = static_cast<std::uint32_t>(worms_per_team.size());
        std::uint32_t team = 0;

        for (const int count : worms_per_team) {
            ++team;
            add_team(team, count);
        }
    }

    MatchState state{};
    ObjectId root = NO_OBJECT;
    ObjectId landscape = NO_OBJECT;
    std::vector<ObjectId> teams;               // by team, from 0
    std::vector<std::vector<ObjectId>> worms;  // by team and slot, from 0
    EventLog events;                           // what the match told, through deliver() and call()

    Manager& manager() { return state.objects.get<Manager>(root); }

    Team& team(std::uint32_t number) { return state.objects.get<Team>(teams[number - 1]); }

    Worm& worm(std::uint32_t team_number, std::uint32_t slot) {
        return state.objects.get<Worm>(worms[team_number - 1][slot - 1]);
    }

    ObjectId worm_id(std::uint32_t team_number, std::uint32_t slot) { return worms[team_number - 1][slot - 1]; }

    WormRecord& record(std::uint32_t team_number, std::uint32_t slot) {
        return state.data.teams.teams[team_number - 1].worms[slot - 1];
    }

    // Puts a team into another alliance, in the roster and the team records.
    void set_alliance(std::uint32_t team_number, std::int8_t alliance) {
        state.settings.roster[team_number - 1].alliance = alliance;

        if (team_number < state.data.teams.teams.size()) {
            state.data.teams.teams[team_number].previous_alliance_group = alliance;
        } else {
            state.data.teams.last_team_alliance_group = alliance;
        }
    }

    void deliver(ObjectId target, const Message& message) {
        MatchStage stage(state.objects, state, &events);
        stage.deliver(target, message);
    }

    // Runs f(object, delivery) on an object as a handler would.
    template <typename F>
    void call(ObjectId target, F&& f) {
        MatchStage stage(state.objects, state, &events);
        stage.call(target, std::forward<F>(f));
    }

private:
    void enter_world(ObjectId id, std::uint32_t layer) {
        state.world.entities.append(id);
        state.world.layers[layer].append(id);
    }

    void add_team(std::uint32_t number, int count) {
        Team team_object{};
        team_object.keys = {.first = static_cast<std::uint8_t>(number),
                            .second = static_cast<std::uint8_t>(RegistryKind::TEAM)};
        team_object.block.team = static_cast<std::int32_t>(number);
        // A team's current worm, the first until its turns move on.
        team_object.block.worm = count > 0 ? 1 : 0;
        const ObjectId team_id = state.objects.add(root, team_object);
        teams.push_back(team_id);
        worms.emplace_back();
        RosterTeam& roster = state.settings.roster[number - 1];
        roster.player = static_cast<std::int8_t>(number - 1);
        roster.alliance = static_cast<std::int8_t>(number - 1);
        roster.worm_count = static_cast<std::uint32_t>(count);
        TeamRecord& record = state.data.teams.teams[number - 1];
        record.worm_count = count;
        record.player = static_cast<std::int32_t>(number - 1);
        set_alliance(number, static_cast<std::int8_t>(number - 1));

        for (int slot = 1; slot <= count; ++slot) {
            Worm worm_object{};
            worm_object.keys = {.first = static_cast<std::uint8_t>(16 * number + static_cast<std::uint32_t>(slot)),
                                .second = static_cast<std::uint8_t>(RegistryKind::WORM)};
            worm_object.block.team = number;
            worm_object.block.slot = static_cast<std::uint32_t>(slot);
            worm_object.block.facing = 1;
            worm_object.block.handle_slot = -1;
            EntityBlock& entity = worm_object.entity.block;
            entity.layer = Layer::STANDING_WORMS;
            entity.state = 101;
            entity.mass = math::Fixed::from_int(1);
            entity.impulse_scale = math::Fixed::from_int(1);
            entity.x = math::Fixed::from_int(100 * static_cast<std::int32_t>(number) + 30 * slot);
            entity.y = math::Fixed::from_int(500);
            const ObjectId worm_id = state.objects.add(team_id, worm_object);
            worms.back().push_back(worm_id);
            enter_world(worm_id, 2);
            WormRecord& worm_record = record.worms[static_cast<std::size_t>(slot - 1)];
            worm_record.health = 100;
            worm_record.control_state = WormState::IDLE;
        }
    }
};

}  // namespace wh::sim::testing

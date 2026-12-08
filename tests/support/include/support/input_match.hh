// SPDX-License-Identifier: GPL-3.0-or-later
// A match for the producers' tests: teams of this machine's player, one worm
// each, keyed as WA.exe keys them, with what wh-sim's handler leaves for the
// input (the turn started, the cursor taken) told to a MatchInput by hand.
#pragma once

#include <wh/controls/commands/match_input.hh>
#include <wh/controls/profile/wa_bindings.hh>
#include <wh/sim/state/manager.hh>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <iterator>
#include <utility>
#include <vector>

namespace wh::controls::testing {

namespace math = wh::math;

class InputMatch {
public:
    static constexpr std::int32_t VERSION = 500;
    static constexpr std::int32_t MAP_WIDTH = 1920;
    static constexpr std::int32_t WATER_LEVEL = 1000;

    explicit InputMatch(std::int32_t teams = 1) {
        state.setup.has_display = true;
        state.settings.logic_version = VERSION;
        state.settings.local_player = 0;
        state.setup.map_right = math::Fixed::from_int(MAP_WIDTH);
        state.data.frame.water_level = WATER_LEVEL;
        const sim::ObjectId root = state.objects.add_root(sim::Manager{});
        state.data.teams.team_count = static_cast<std::uint32_t>(teams);
        state.settings.team_count = static_cast<std::uint8_t>(teams);
        state.settings.alliance_count = static_cast<std::uint8_t>(teams);

        for (std::int32_t number = 1; number <= teams; ++number) {
            sim::Team team{};
            team.keys = {.first = static_cast<std::uint8_t>(number),
                         .second = static_cast<std::uint8_t>(std::to_underlying(sim::RegistryKind::TEAM))};
            team.block.team = number;
            team.block.player = number - 1;
            team.block.worm = 1;
            team.block.has_turn = number == 1 ? 1 : 0;
            team.block.weapon_choice_open = 1;
            const sim::ObjectId team_id = state.objects.add(root, team);
            teams_.push_back(team_id);
            sim::Worm worm{};
            worm.keys = {.first = static_cast<std::uint8_t>(16 * number + 1),
                         .second = static_cast<std::uint8_t>(std::to_underlying(sim::RegistryKind::WORM))};
            worm.entity.block.state = std::to_underlying(sim::WormState::IDLE);
            worms_.push_back(state.objects.add(team_id, worm));
            // Each team its own alliance, number - 1: in the roster, and in the
            // team records' shifted alliance slots.
            state.settings.roster[static_cast<std::size_t>(number - 1)].player = static_cast<std::int8_t>(number - 1);
            state.settings.roster[static_cast<std::size_t>(number - 1)].alliance = static_cast<std::int8_t>(number - 1);

            if (number < 6) {
                state.data.teams.teams[static_cast<std::size_t>(number)].previous_alliance_group = number - 1;
            } else {
                state.data.teams.last_team_alliance_group = number - 1;
            }

            sim::TeamRecord& record = state.data.teams.teams[static_cast<std::size_t>(number - 1)];
            record.worm_count = 1;
            record.worms[0].health = 100;
            record.worms[0].control_state = sim::WormState::IDLE;
        }

        devices.set_window({.shortcuts = false});
    }

    sim::MatchState state{};
    Devices devices;
    MatchInput input{ActionReader(EdgeModel::WA, wa_bindings())};

    sim::Team& team(std::int32_t number = 1) {
        return state.objects.get<sim::Team>(teams_[static_cast<std::size_t>(number - 1)]);
    }

    sim::Worm& worm(std::int32_t number = 1) {
        return state.objects.get<sim::Worm>(worms_[static_cast<std::size_t>(number - 1)]);
    }

    sim::WormRecord& record(std::int32_t number = 1) {
        return state.data.teams.teams[static_cast<std::size_t>(number - 1)].worms[0];
    }

    [[nodiscard]] sim::ObjectId team_id(std::int32_t number = 1) const {
        return teams_[static_cast<std::size_t>(number - 1)];
    }

    [[nodiscard]] sim::ObjectId worm_id(std::int32_t number = 1) const {
        return worms_[static_cast<std::size_t>(number - 1)];
    }

    // The worm's state, in its entity and its record.
    void set_state(sim::WormState state_now, std::int32_t number = 1) {
        worm(number).entity.block.state = std::to_underlying(state_now);
        record(number).control_state = state_now;
    }

    // Message TURN_STARTS for the team, as wh-sim tells it, and the input's reaction
    // in the produce after it.
    void start_turn(std::int32_t number = 1) {
        input.on_event(sim::TurnStarts{.team = number});
        input.on_event(sim::CursorReleased{.team = number});
        static_cast<void>(produce());
    }

    // The team takes the cursor: the cursor over the worm.
    void take_cursor(std::int32_t number = 1, std::int32_t x = 0, std::int32_t y = 0) {
        input.on_event(sim::CursorTaken{.team = number, .x = x, .y = y});
    }

    void key(Key which, bool down) { static_cast<void>(devices.apply(KeyEvent{.key = which, .down = down})); }

    void tap(Key which) {
        key(which, true);
        key(which, false);
    }

    void button(MouseButton which, bool down) {
        static_cast<void>(devices.apply(PointerButtonEvent{.button = which, .down = down}));
    }

    void move(std::int32_t dx, std::int32_t dy) { static_cast<void>(devices.apply(PointerMotion{.dx = dx, .dy = dy})); }

    std::vector<sim::Command> produce() { return input.produce(state, devices); }

    // The ids of what a produce made, in order.
    std::vector<sim::MessageId> produce_ids() {
        const std::vector<sim::Command> commands = produce();
        std::vector<sim::MessageId> ids;
        std::ranges::transform(commands, std::back_inserter(ids),
                               [](const sim::Command& command) { return command.id; });
        return ids;
    }

private:
    std::vector<sim::ObjectId> teams_;
    std::vector<sim::ObjectId> worms_;
};

// A command's payload words.
inline std::vector<std::int32_t> words(const sim::Command& command) {
    return {command.payload.begin(), command.payload.end()};
}

}  // namespace wh::controls::testing

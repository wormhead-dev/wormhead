// SPDX-License-Identifier: GPL-3.0-or-later
// This machine's part in each step of a match it plays: the teams' commands
// and the key presses the step asks for, as wh-controls reads them from the
// frame's devices (match_engine::LiveInput).
#pragma once

#include <wh/controls/actions/action_reader.hh>
#include <wh/controls/actions/binding_set.hh>
#include <wh/controls/actions/edge_model.hh>
#include <wh/controls/commands/match_input.hh>
#include <wh/controls/devices/devices.hh>
#include <wh/match_engine/engine.hh>
#include <wh/sim/command.hh>
#include <wh/sim/match/placement.hh>
#include <wh/sim/state/local_input.hh>
#include <wh/sim/state/match_state.hh>

#include <vector>

namespace wh::game {

struct LiveKeys final : match_engine::LiveInput {
    // The open weapon panel's lit cell follows the panel's controls, the
    // gamepad's D-pad at first, which pick the weapon there and close the
    // panel, as well as the pointer moving over it and clicking. The
    // pointer's buttons are where the player put them, the mouse's too.
    explicit LiveKeys(const controls::BindingSet& bindings)
        : input(controls::ActionReader(controls::EdgeModel::WA, bindings)) {
        input.set_own_panel(true);
        input.set_mouse_bound(true);
    }

    std::vector<sim::Command> produce(const sim::MatchState& match) override { return input.produce(match, *devices); }

    sim::LocalInput keys(const sim::MatchState& match) override { return input.local_input(match, *devices); }

    std::vector<sim::PlacementProbe> probes() override { return input.take_probes(); }

    controls::MatchInput input;
    // The devices of the frame the steps are taken in.
    controls::Devices* devices = nullptr;
};

}  // namespace wh::game

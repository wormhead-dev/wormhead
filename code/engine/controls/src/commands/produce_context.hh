// SPDX-License-Identifier: GPL-3.0-or-later
// What every producer works with: the match it reads, the input it asks,
// this machine's state it keeps, and the commands it adds to.
#pragma once

#include <wh/controls/actions/action_reader.hh>
#include <wh/controls/commands/cursor.hh>
#include <wh/controls/commands/team_input.hh>
#include <wh/controls/devices/devices.hh>
#include <wh/controls/devices/pointer.hh>
#include <wh/controls/engine/local_action.hh>
#include <wh/controls/focus/focus_stacks.hh>
#include <wh/controls/panel/weapon_panel.hh>
#include <wh/sim/match.hh>
#include <wh/sim/match/placement.hh>
#include <wh/sim/messages/payload.hh>
#include <wh/sim/state/match_state.hh>

#include <bit>
#include <cstdint>
#include <string_view>
#include <vector>

namespace wh::controls {

struct ProduceContext {
    const sim::MatchState& match;
    Devices& devices;
    ActionReader& reader;
    Pointer& pointer;
    FocusStacks& focus;
    Cursor& cursor;
    std::int32_t player = 0;  // the player this machine plays
    bool playback = false;    // this machine plays a recording
    bool& away;
    std::vector<sim::Command>& commands;
    std::vector<std::string_view>& unported;
    WeaponPanel& panel;
    std::vector<PanelCue>& cues;
    // The panel chose a weapon.
    bool& panel_chose;
    // What the displayed frame asks of the front end.
    std::vector<LocalAction>& actions;
    // The worms' placement queries a click asked, for the engine to ask of
    // the match itself (wh/sim/match/placement.hh).
    std::vector<sim::PlacementProbe>& probes;
    // The front end draws the panel itself (MatchInput::set_own_panel).
    bool own_panel = false;

    // The four ways a control is asked about (query.hh).
    [[nodiscard]] bool held(Action action) { return reader.held(devices, action); }

    [[nodiscard]] bool pressed(Action action) { return reader.pressed(devices, action); }

    [[nodiscard]] bool pressed_once(Action action) { return reader.pressed_once(devices, action); }

    [[nodiscard]] bool taken(Action action) { return reader.taken(devices, action); }

    // A command for the next step, its payload the words as WA.exe writes them.
    template <sim::WordLayout T>
    void push(const T& words) {
        const auto array = std::bit_cast<std::array<std::int32_t, sim::WORDS_IN<T>>>(words);
        commands.push_back({.id = T::ID,
                            .payload = std::vector<std::int32_t>(array.begin(), array.end()),
                            .size = static_cast<std::int32_t>(sizeof(T))});
    }

    // A case the produce reached that WORMHEAD does not handle yet.
    void note(std::string_view what) { unported.push_back(what); }
};

}  // namespace wh::controls

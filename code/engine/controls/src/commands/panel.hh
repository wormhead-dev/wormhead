// SPDX-License-Identifier: GPL-3.0-or-later
// The weapon panel's input: the two that drive it (the turn's team on
// message PRODUCE_INPUT, the manager every displayed frame) and the teams' own parts of
// the displayed frames (messages POINTER_MOVED and DISPLAY_FRAME).
#pragma once

#include <commands/produce_context.hh>

#include <wh/sim/state/team.hh>

#include <cstdint>
#include <optional>

namespace wh::controls {

// What the panel asks whoever drives it: a team or the manager.
class PanelSource {
public:
    PanelSource() = default;
    PanelSource(const PanelSource&) = delete;
    PanelSource& operator=(const PanelSource&) = delete;
    PanelSource(PanelSource&&) = delete;
    PanelSource& operator=(PanelSource&&) = delete;

    // The team, 0 for the manager.
    [[nodiscard]] virtual std::int32_t team() const = 0;
    [[nodiscard]] virtual bool can_activate() = 0;
    [[nodiscard]] virtual bool has_no_weapons() = 0;
    [[nodiscard]] virtual bool activation_blocked() = 0;
    [[nodiscard]] virtual bool cancelled() = 0;

protected:
    // Not destroyed through the interface.
    ~PanelSource() = default;
};

// The weapon taken, if any. Only a team's panel takes one: the manager drives a
// panel of no team, which is never its team's own alliance.
[[nodiscard]] std::optional<sim::Weapon> process_panel(ProduceContext& context, PanelSource& source);

// A front end's own panel's keys, live while it is open and taking their
// controls from the actions under them (Capture::BOUND), as the panel opens
// and closes; nothing for WA.exe's panel.
void keep_panel_context(ActionReader& reader, const WeaponPanel& panel, bool own_panel);

// The manager's turn at the panel, every displayed frame (its message DISPLAY_FRAME);
// `place` is its own place in the pointer's stack.
void produce_manager_panel(ProduceContext& context, FocusHandle place);

// A team's DISPLAY_FRAME: whether the panel's team may choose.
void team_frame(ProduceContext& context, const sim::Team& team);

// A team's POINTER_MOVED: the open panel's pointer, then the cursor.
void team_cursor_frame(ProduceContext& context, const sim::Team& team, TeamInput& input, std::int32_t step_state);

// The cursor's move between steps.
void move_cursor_frame(ProduceContext& context, const sim::Team& team, TeamInput& input, std::int32_t step_state);

}  // namespace wh::controls

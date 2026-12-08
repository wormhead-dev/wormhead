// SPDX-License-Identifier: GPL-3.0-or-later
// The engine's own keys and the camera's reading of the pointer, each
// displayed frame: what they ask goes to the front end as local actions.
#pragma once

#include <commands/produce_context.hh>

#include <wh/controls/commands/match_input.hh>
#include <wh/controls/engine/chat_line.hh>

#include <cstdint>
#include <optional>

namespace wh::controls {

// What the engine's keys keep between frames.
struct EngineInput {
    ChatLine& chat;
    bool& camera_held;
    bool& camera_tracking;
    // The frame Space ended the replay's slow motion on.
    std::optional<std::uint32_t>& slowdown_ended;
    // The front end's font and clipboard for the chat line, or none.
    const ChatHost* host;
};

// Home holds the camera while the chat line is shut.
void hold_camera(ProduceContext& context, EngineInput& engine);

// The manager's 132: Shift+Delete slides the teams' energy bars out of sight or
// back in, when the match is drawn.
void energy_bars_key(ProduceContext& context);

// The manager's 130: the pointer moves the camera while the manager's place in
// the pointer's stack (`place`) or the chat line's is on top.
void pan_camera(ProduceContext& context, const EngineFrame& frame, EngineInput& engine, FocusHandle place);

// The engine's keys: the playback's keys, the screen's modes and the chat
// line's opening and scrolling; the open console's typing.
void engine_keys(ProduceContext& context, const EngineFrame& frame, EngineInput& engine);

// The history shown or shut, and the lines either shows.
void chat_keys(ProduceContext& context, const EngineFrame& frame, ChatLine& chat);

}  // namespace wh::controls

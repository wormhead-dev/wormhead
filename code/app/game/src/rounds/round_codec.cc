// SPDX-License-Identifier: GPL-3.0-or-later
#include <rounds/round_codec.hh>

#include <wh/controls/actions/action.hh>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

namespace wh::game {

namespace {

static_assert(controls::ACTION_WORDS == protocol::session::ROUND_ACTION_WORDS,
              "round wire format must carry every control action word");
static_assert(controls::ACTION_COUNT <= protocol::session::ROUND_MAX_ACTION_BITS,
              "round wire format must fit every control action bit");

bool is_default_frame(const protocol::session::RoundActionFrame& frame) {
    return frame.elapsed == protocol::session::ROUND_DEFAULT_ELAPSED &&
           frame.step_state == protocol::session::ROUND_DEFAULT_STEP_STATE && !frame.plays_back && !frame.records &&
           !frame.online && !frame.replay_again && frame.pan_threshold == 0 && frame.camera_rest == 0 &&
           frame.phase == 0 && frame.motion_dx == 0 && frame.motion_dy == 0 &&
           frame.held == std::array<std::uint64_t, 2>{} && frame.repeated == std::array<std::uint64_t, 2>{};
}

protocol::session::RoundActionFrame to_wire_frame(std::uint16_t index, const controls::ActionFrame& frame) {
    protocol::session::RoundActionFrame wire;
    wire.frame_index = index;
    wire.elapsed = frame.engine.elapsed;
    wire.step_state = frame.engine.step_state;
    wire.plays_back = frame.engine.plays_back;
    wire.records = frame.engine.records;
    wire.online = frame.engine.online;
    wire.replay_again = frame.engine.replay_again;
    wire.pan_threshold = frame.engine.pan_threshold;
    wire.camera_rest = frame.engine.camera_rest;
    wire.phase = frame.engine.phase;
    wire.motion_dx = frame.motion.dx;
    wire.motion_dy = frame.motion.dy;
    wire.held = frame.held.words();
    wire.repeated = frame.repeated.words();
    return wire;
}

controls::ActionFrame from_wire_frame(const protocol::session::RoundActionFrame& wire) {
    controls::ActionFrame frame;
    frame.engine.elapsed = wire.elapsed;
    frame.engine.step_state = wire.step_state;
    frame.engine.plays_back = wire.plays_back;
    frame.engine.records = wire.records;
    frame.engine.online = wire.online;
    frame.engine.replay_again = wire.replay_again;
    frame.engine.pan_threshold = wire.pan_threshold;
    frame.engine.camera_rest = wire.camera_rest;
    frame.engine.phase = wire.phase;
    frame.motion.dx = wire.motion_dx;
    frame.motion.dy = wire.motion_dy;
    frame.held.words() = wire.held;
    frame.repeated.words() = wire.repeated;
    return frame;
}

controls::ActionFrame default_action_frame() {
    controls::ActionFrame frame;
    frame.engine.elapsed = protocol::session::ROUND_DEFAULT_ELAPSED;
    frame.engine.step_state = protocol::session::ROUND_DEFAULT_STEP_STATE;
    return frame;
}

}  // namespace

std::expected<protocol::session::RoundPayload, std::string> encode_round_input(std::uint32_t round,
                                                                               const RoundInput& input,
                                                                               std::size_t max_frames) {
    if (input.team == 0 && input.frames.empty()) {
        return protocol::session::RoundPayload{.round = round, .teams = {}};
    }

    if (input.team < 1 || input.team > static_cast<std::int32_t>(protocol::session::ROUND_MAX_TEAMS)) {
        return std::unexpected("the round input names a team outside the match's six");
    }

    if (input.frames.size() > max_frames) {
        return std::unexpected("the round input has more frames than the round allows");
    }

    protocol::session::RoundTeamInput team{.team = static_cast<std::uint8_t>(input.team),
                                           .frame_count = static_cast<std::uint16_t>(input.frames.size()),
                                           .frames = {}};
    for (std::size_t index = 0; index < input.frames.size(); ++index) {
        const protocol::session::RoundActionFrame wire =
            to_wire_frame(static_cast<std::uint16_t>(index), input.frames.frames.at(index));
        if (!is_default_frame(wire)) {
            team.frames.push_back(wire);
        }
    }

    return protocol::session::RoundPayload{.round = round, .teams = {std::move(team)}};
}

RoundInputs decode_round_inputs(const std::vector<protocol::session::VerifiedRoundPeer>& verified) {
    RoundInputs inputs;
    for (const protocol::session::VerifiedRoundPeer& peer : verified) {
        for (const protocol::session::RoundTeamInput& team : peer.payload.teams) {
            controls::ActionLog log;
            log.frames.assign(team.frame_count, default_action_frame());
            for (const protocol::session::RoundActionFrame& frame : team.frames) {
                log.frames.at(frame.frame_index) = from_wire_frame(frame);
            }

            inputs.push_back({.team = team.team, .frames = std::move(log)});
        }
    }

    // Sort strictly by team number so every surviving machine constructs
    // RoundPlayback in identical order regardless of peer ownership.
    std::ranges::sort(inputs, {}, &RoundInput::team);
    return inputs;
}

}  // namespace wh::game

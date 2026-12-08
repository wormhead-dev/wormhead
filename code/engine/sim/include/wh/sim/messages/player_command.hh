// SPDX-License-Identifier: GPL-3.0-or-later
// The engine's commands about a player while a recording plays: 6 notes
// its leaving, 13 is its report, 109 its leaving and why, 112 a peer's
// report about another, 119 its quitting, and 22 a peer's end of the
// match. The manager never takes the first four.
#pragma once

#include <wh/sim/messages/message.hh>
#include <wh/sim/messages/payload.hh>

#include <cstddef>
#include <cstdint>

namespace wh::sim {

// Why a player left, NONE while it plays. LEFT, 7, 8, 11 and 12 take it out
// of the match, and 4 and 5 too unless a later recording keeps it; 2 and 3
// only disconnect it; OUT_OF_STEP and 10 leave it connected; 9 changes
// nothing. 2 and 3 are drops, and 7, 8, 11 and 12 the checksum's ways.
enum class LeaveReason : std::int32_t {
    NONE = 0,
    LEFT = 1,
    REASON_2 = 2,
    REASON_3 = 3,
    REASON_4 = 4,
    REASON_5 = 5,
    OUT_OF_STEP = 6,
    REASON_7 = 7,
    REASON_8 = 8,
    REASON_9 = 9,
    REASON_10 = 10,
    REASON_11 = 11,
    REASON_12 = 12,
};

// How a round ended (the engine's end state, which command 22 carries): PLAYING
// while it has not, QUIT and DRAW for the menu's quit and draw, ROUND_OVER once
// the manager saw it over, and once the game state is set, that state's value
// (GameState; GAME_OVER is GameState::OVER). DRAW, FAULT, UNKNOWN_7,
// PLAYBACK_SETTLED and UNKNOWN_9 name no winner.
enum class EndState : std::int32_t {
    PLAYING = 0,
    QUIT = 1,
    DRAW = 2,
    ROUND_OVER = 3,
    GAME_OVER = 4,
    UNKNOWN_5 = 5,
    FAULT = 6,
    UNKNOWN_7 = 7,
    PLAYBACK_SETTLED = 8,
    UNKNOWN_9 = 9,
};

// A player's report (command 13's word 1). Before the rules read it, any
// report leaves the player. Once they do, from header format 7 CODE_MINUS_1
// leaves it for LeaveReason::LEFT, CODE_2 for REASON_7 and CODE_4 for
// REASON_8; CODE_1, and CODE_0 from a participant of version 17, for
// OUT_OF_STEP. CODE_5, like any other, changes nothing.
enum class PeerReportCode : std::int32_t {
    CODE_MINUS_1 = -1,
    CODE_0 = 0,
    CODE_1 = 1,
    CODE_2 = 2,
    CODE_4 = 4,
    CODE_5 = 5,
};

struct PlayerLeaveNoted {
    static constexpr MessageId ID = MessageId::TEAM_CONTROL;
    std::int32_t player = 0;  // [0]
    friend bool operator==(const PlayerLeaveNoted&, const PlayerLeaveNoted&) = default;
};

struct PlayerReport {
    static constexpr MessageId ID = MessageId::TEAM_STATUS;
    std::int32_t player = 0;  // [0]
    PeerReportCode code = PeerReportCode::CODE_0;  // [1]
    friend bool operator==(const PlayerReport&, const PlayerReport&) = default;
};

struct PlayerLeft {
    static constexpr MessageId ID = MessageId::PLAYER_LEFT;
    std::int32_t player = 0;  // [0]
    LeaveReason reason = LeaveReason::NONE;  // [1]: taken as none past REASON_5
    friend bool operator==(const PlayerLeft&, const PlayerLeft&) = default;
};

// Command 22, a peer's end of the match, which every recording ends with
// (the match's teardown writes the engine's end state and 0).
// the match's command dispatch ends the round with it when its first word is
// PLAYING, QUIT or DRAW, or its second word 0.
struct MatchEnd {
    static constexpr MessageId ID = MessageId::MATCH_END;
    EndState kind = EndState::PLAYING;  // [0]: the engine's end state the round ends with
    std::int32_t answer = 0;            // [1]: non-zero for an answer, of kinds ROUND_OVER to UNKNOWN_9
    friend bool operator==(const MatchEnd&, const MatchEnd&) = default;
};

struct PlayerQuits {
    static constexpr MessageId ID = MessageId::PLAYER_QUITS;
    std::int32_t player = 0;  // [0]
    friend bool operator==(const PlayerQuits&, const PlayerQuits&) = default;
};

// What one player reports about another.
struct PeerReport {
    static constexpr MessageId ID = MessageId::BLOB;
    std::int32_t from = 0;  // [0]: the reporting player
    std::int32_t size = 0;  // [1]: the report's bytes
    // [2]: its low byte the report's kind, its second byte (signed) the
    // player it is about.
    std::int32_t kind_about = 0;
    friend bool operator==(const PeerReport&, const PeerReport&) = default;
};

static_assert(sizeof(PlayerLeaveNoted) == 4 && sizeof(PlayerReport) == 8 && sizeof(PlayerLeft) == 8 &&
              offsetof(PlayerReport, code) == 4 && offsetof(PlayerLeft, reason) == 4);
static_assert(WordLayout<PlayerLeaveNoted> && MessageType<PlayerLeaveNoted>);
static_assert(WordLayout<PlayerReport> && MessageType<PlayerReport>);
static_assert(WordLayout<PlayerLeft> && MessageType<PlayerLeft>);
static_assert(sizeof(MatchEnd) == 8 && WordLayout<MatchEnd> && MessageType<MatchEnd>);
static_assert(sizeof(PlayerQuits) == 4 && WordLayout<PlayerQuits> && MessageType<PlayerQuits>);
static_assert(sizeof(PeerReport) == 12 && offsetof(PeerReport, kind_about) == 8);
static_assert(WordLayout<PeerReport> && MessageType<PeerReport>);

}  // namespace wh::sim

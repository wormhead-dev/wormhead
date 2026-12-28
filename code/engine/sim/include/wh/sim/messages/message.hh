// SPDX-License-Identifier: GPL-3.0-or-later
// What one registered object hands another. WA.exe's message handler
// takes the sender, a message id, the payload's size in bytes
// and a pointer to it; wh-sim's handlers take the same as a Message.
#pragma once

#include <wh/sim/stage/object_id.hh>

#include <cstdint>
#include <span>

namespace wh::sim {

// The message ids wh-sim's handlers and senders name, after what they do.
// Commands from the network or a replay arrive with their command id as the
// message id, so any other value may appear too; the engine keeps some
// commands for itself. Ids whose sender or effect is not known yet are
// named UNKNOWN_<id>. A message's words are read and written through the
// layouts in this directory (payload.hh).
enum class MessageId : std::int32_t {
    CONTROL_SPACER = 0,  // a routed replay's control spacer
    PRE_PHYSICS = 1,          // first in each step; the manager runs the world's physics after passing it on
    FRAME = 2,               // the step's logic
    RENDER = 3,              // between steps: drawing
    PRODUCE_INPUT = 4,        // between steps: the local team's input
    PRESENTATION = 5,        // between steps: the presentation objects' tick
    TEAM_CONTROL = 6,         // engine commands, by their names in wh::protocol::commands
    CRATE_COLLECTED = 7,      // word 2: the crate's kind; a health crate (2) cures poison
    SYNC_CHECKSUM = 8,
    START_CHECKSUM = 9,
    LOADING_PERCENT = 10,  // a peer's loading screen, each 4%
    WORM_DIED = 11,           // a dead worm leaves the match (to the manager)
    TIMING_REPORT = 12,       // a player's timing, or a player quitting (pumped_quit)
    TEAM_STATUS = 13,
    OLD_RULE_ON = 14,         // before logic version -1 the manager turns an old rule on and passes it on
    CHAT = 15,
    CAMERA = 16,             // the camera
    AIM_POSITION = 17,        // where the turn's worm aims, for the camera and the cursor
    SET_TARGET_HANDLE = 18,  // the cursor's target picture for a team (word 1): the girder keys
    SET_CURSOR_WAY = 19,  // the cursor arrow's way for a team (word 1, -1 or 1): the direction keys
    CELEBRATE = 20,          // the winners celebrate
    ROUND_OVER = 21,
    MATCH_END = 22,           // a peer's end of the match; every recording ends with it
    ANNOUNCE = 23,           // at a step's start once the match asked for it
    TURN_OVER = 24,
    HOME_RUN = 25,            // a worm batted off the map; the manager counts it for the shown worm
    ARM_POSITION_LOCK = 26,
    CAPTURE_POSITION_LOCK = 27,
    EXPLOSION = 28,          // an explosion's impulse, sent to the manager and passed down
    EXPLOSION_HIT = 29,       // an entity tells the manager how hard an explosion hit it
    WALK_LEFT = 30,           // the movement keys, held
    WALK_RIGHT = 31,
    AIM_UP = 32,
    AIM_DOWN = 33,
    FACE_LEFT = 34,
    FACE_RIGHT = 35,
    JUMP = 36,               // Return
    BACKFLIP = 37,           // Backspace
    FIRE = 38,               // the fire key, and its release
    FIRE_RELEASED = 39,
    END_TURN = 40,            // the turn ends at once
    SWIM = 41,
    LEAVE_WATER = 42,         // a swimming worm stands again
    SURRENDER = 43,
    DETONATE = 44,           // the fire key while the team's shot flies
    STEER_LEFT = 45,          // the turn keys while a walking shot walks
    STEER_RIGHT = 46,
    SET_FUSE = 47,            // the weapon's settings: the number keys and others
    SET_COUNT = 48,
    SET_BOUNCE = 49,
    SET_TARGET = 50,          // the cursor's target
    SELECT_WEAPON = 51,
    TURN_STARTS = 52,         // a team's worm starts its turn
    WORM_DONE = 53,           // the turn's worm may act no more
    WORM_FREE = 54,           // and again
    TURN_ENDS = 55,           // the turn's worm leaves its turn
    TURN_STARTED = 56,
    WORM_TURN_OVER = 57,
    SUDDEN_DEATH = 58,
    HEALTH_DROP = 59,         // sudden death's drop of every worm's health
    RETREAT_STARTS = 60,      // weapon choices and charges wait
    RETREAT_ENDS = 61,
    POISON = 62,             // the poisoned worms lose health
    SWITCH_WORM = 63,         // word 1: the team's next worm
    COLLAPSE = 64,           // the worm lies down where it comes to rest
    COLLAPSE_DEAD = 65,
    LOSE_ALL_HEALTH = 66,
    NEXT_WORM = 67,           // the worm select key
    SHOW_DAMAGE = 68,
    ACTIVATE = 69,           // the turn's worm may act; weapons may be chosen
    CLOSE_WEAPON_CHOICE = 70,  // the worm stops aiming; weapons may not be chosen
    KEY_PRESSED = 71,         // any key of the turn's player
    HEALTH_LOST = 72,
    WEAPON_USED = 73,
    WEAPON_PUT_AWAY = 74,
    PUSH = 75,               // a weapon's push on an entity
    PROJECTILE_LAUNCHED = 76,
    CRATE_PINGED = 77,
    PROJECTILE_GONE = 78,
    FLIGHT_STARTED = 79,  // a walking shot takes to the air; a team counts it up
    FLIGHT_ENDED = 80,  // and lands; a team counts it down
    POISONED = 81,
    DETONATOR_ARMED = 82,     // a shot its team's fire key sets off flies; a team counts them
    DETONATOR_GONE = 83,
    SET_WIND_TARGET = 84,      // the new wind, in the first payload word
    STATUS_LINE = 85,         // a line for the line queue
    SPAWN_PARTICLE = 86,      // to the particle pool, registry keys (0, 26)
    SPAWN_DEBRIS = 87,        // to the debris pool, registry keys (0, 19): a chip knocked out of the land
    FOCUS_WORMS = 88,         // a team's turn begins: its worms' handles become the newest
    WATER_RISE = 89,
    FLASH = 90,
    RAIN = 91,               // a scheme event: weapons rain
    BLOW_UP_CRATE = 92,       // sets a crate off
    EARTHQUAKE = 93,
    SCALES_OF_JUSTICE = 94,
    CRATE_BONUS = 95,         // a collected crate's bonus: word 0 to the team's figure, word 1 seconds to the turn
    WAIT = 96,               // the turn's timer stops
    TEAM_READY = 97,          // and runs again
    LOCK_FACING = 98,
    CHECKSUM_STATUS = 99,  // a replay's checksum line, formats 12 to 16
    UNKNOWN_102 = 102,      // two words, in replays of format 11 only; the engine takes it and does nothing
    TEAM_ROUTING = 104,
    CHECKSUM_DISAGREED = 107,  // a participant's checksum that differed from the recording machine's
    END_OF_INPUT = 108,  // the engine's end of a step's commands
    PLAYER_LEFT = 109,        // a player left, and why
    BAD_PACKET = 110,  // a packet that would not unpack: "invalid data received from" its player
    BAD_COMMANDS = 111,  // the rest of a packet that would not decode, the same line
    BLOB = 112,
    PACKETS_SKIPPED = 116,  // a connection's packet index jumped: "Skipped packet?"
    ROUND_END_BEGINS = 117,   // the round begins to end: a worm owed a placement takes it from its ammunition
    EXPLOSION_WARNING = 118,  // a projectile on its way; worms in its path get ready
    PLAYER_QUITS = 119,  // a player quits
    TIMEOUT = 121,           // the turn's time ran out
    REPLAY_OVER = 122,        // the instant replay's slow motion was cut short and it is over
    SHOT_STOPPED = 123,       // a walking shot landed; a team counts it up
    STOPPED_SHOT_GONE = 124,   // and down when the shot is gone
    UTILITY_EFFECT = 125,     // word 2: the utility's weapon kind
    TURN_TIME_EXTENDED = 126,  // a team's turn grows; a walking shot's fuse grows with it
    INPUT_SCAN = 127,         // the step has input commands before its frame
    WEAPON_SCAN = 128,        // a weapon selection among them (command 51)
    TARGET_SCAN = 129,        // a target among them (command 50)
    CAMERA_POINTER = 130,     // a displayed frame's pointer moves the camera's target (the manager's)
    POINTER_MOVED = 131,      // a displayed frame's pointer and cursor move (a team's)
    DISPLAY_FRAME = 132,      // a displayed frame: the panel, the slides and the energy bars move
    DETONATE_OWED = 134,      // a cluster shot went off early: its team's input detonates next
    // WORMHEAD's own, far past WA.exe's: the online rounds' commands (round_gate.hh).
    OPEN_ROUND = 1000,    // the next turn, waiting at the round gate, starts
    TURN_TIME_UP = 1001,  // a team's time has run out before its clock
};

struct Message {
    MessageId id;
    ObjectId sender = NO_OBJECT;
    // The payload as dwords (messages/payload.hh); size is WA.exe's byte count,
    // which no handler reads yet.
    std::span<const std::int32_t> payload{};
    std::int32_t size = 0;
    // The sender's buffer itself, for the few receivers that write into it as
    // WA.exe's do for the ones after them (an explosion's word 5 below logic
    // version 78); empty when the sender gave none.
    std::span<std::int32_t> shared{};
};

// The same message under another id, its sender and words unchanged (a team
// passes messages TURN_STARTS and SURRENDER on as LEAVE_WATER; the engine
// sends commands 51 and 50 again as messages WEAPON_SCAN and TARGET_SCAN).
[[nodiscard]] constexpr Message relabelled(const Message& message, MessageId id) {
    Message copy = message;
    copy.id = id;
    return copy;
}

}  // namespace wh::sim

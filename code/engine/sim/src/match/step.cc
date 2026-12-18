// SPDX-License-Identifier: GPL-3.0-or-later
#include <manager/crate_drop.hh>
#include <match/camera.hh>
#include <match/handlers.hh>
#include <match/presence.hh>
#include <match/realtime.hh>
#include <teams/team_records.hh>
#include <weapons/weapon_settings.hh>

#include <wh/ids/weapon.hh>
#include <wh/sim/match.hh>
#include <wh/sim/match_observer.hh>
#include <wh/sim/messages/player_command.hh>
#include <wh/sim/messages/team_message.hh>
#include <wh/sim/state/match_setup.hh>

#include <algorithm>
#include <array>
#include <cassert>
#include <cstddef>
#include <cstdint>
#include <span>
#include <type_traits>
#include <utility>
#include <variant>

namespace wh::sim {

namespace {

Message message_of(const Command& command, ObjectId root) {
    return {.id = command.id, .sender = root, .payload = command.payload, .size = command.size};
}

Message bare(MessageId id, ObjectId root) { return {.id = id, .sender = root}; }

// What the engine does with a command before the manager sees it: most go
// to the manager; the network, checksum and replay ones stay in the
// engine, and a few end the engine's step there: with no frame when the
// dispatcher returns -1, with the engine's own when it returns -2.
enum class Route {
    MANAGER,
    ENGINE,
    ENDS_STEP,
    ENDS_STEP_FRAMED,
};

// Case 22, a peer's end of the match {kind, answer}: the manager takes it
// when it is no answer or its kind is PLAYING, QUIT or DRAW, compared
// unsigned; the round's end it may begin is the engine's.
bool ends_match(const Message& message) {
    const auto end = decode<MatchEnd>(message);
    return end.answer == 0 || end.kind == EndState::PLAYING || end.kind == EndState::QUIT || end.kind == EndState::DRAW;
}

// Command 112 on a played recording: a peer's report {team,
// size, kind, about,...} of kind 2 (at least 0x12 bytes), 3 (0xE) or 4
// (0xA), from and about players of the match, is shown, and the dispatcher
// then returns -1. Its other store only picks the text of later leave
// messages.
bool ends_step(const MatchState& state, const Message& message) {
    if (message.payload.size() < 3) {
        return false;
    }

    const auto report = decode<PeerReport>(message);
    const auto players = static_cast<std::uint32_t>(state.settings.participant_count);
    if (static_cast<std::uint32_t>(report.from) >= players) {
        return false;
    }

    const auto size = static_cast<std::uint32_t>(report.size);
    const auto kind = static_cast<std::uint8_t>(report.kind_about);
    const auto about = static_cast<std::int8_t>(report.kind_about >> 8);
    const std::uint32_t least = kind == 2 ? 0x12u : kind == 3 ? 0xEu : kind == 4 ? 0xAu : 0u;
    if (least == 0 || size < least) {
        return false;
    }

    // Read signed, then compared unsigned.
    return static_cast<std::uint32_t>(static_cast<std::int32_t>(about)) < players;
}

// By the rules the manager hears message
// 117.
void round_end_message(MatchStage& stage, const MatchState& state, ObjectId root) {
    if (state.settings.rules().round_end_tells_manager()) {
        stage.deliver(root, bare(MessageId::ROUND_END_BEGINS, root));
    }
}

Route route_of(const Command& command, MatchState& state, ObjectId root) {
    const bool playback = state.settings.plays_recording;
    const Message message = message_of(command, root);

    switch (command.id) {
    case MessageId::TEAM_STATUS: {
        const auto report = decode<PlayerReport>(message);

        if (playback) {
            report_player(state, report.player, report.code);
        }

        // With peers, the report of the player whose team is in play ends
        // the step with no frame, played or not.
        const ActiveTeams& active = state.transient.active_teams;
        if (state.settings.peers && active.with_player != 0 && report.player == active.last_player) {
            return Route::ENDS_STEP;
        }

        return Route::ENGINE;
    }
    case MessageId::TEAM_CONTROL:
        if (playback) {
            note_leaving(state, decode<PlayerLeaveNoted>(message).player);
        }

        return Route::ENGINE;
    case MessageId::PLAYER_LEFT:
        if (playback) {
            const auto left = decode<PlayerLeft>(message);
            player_leaves(state, left.player,
                          static_cast<std::uint32_t>(left.reason) > static_cast<std::uint32_t>(LeaveReason::REASON_5)
                              ? LeaveReason::NONE
                              : left.reason);
        }

        return Route::ENGINE;
    case MessageId::SURRENDER:
        return team_quits(state, decode<Surrender>(message).team) ? Route::ENGINE : Route::MANAGER;
    case MessageId::BLOB:
        return playback && ends_step(state, message) ? Route::ENDS_STEP : Route::ENGINE;
    case MessageId::CONTROL_SPACER:
    case MessageId::SYNC_CHECKSUM:
    case MessageId::START_CHECKSUM:
    case MessageId::LOADING_PERCENT:
    case MessageId::CHAT:
    case MessageId::CHECKSUM_STATUS:
    case MessageId::UNKNOWN_102:
    case MessageId::TEAM_ROUTING:
    case MessageId::CHECKSUM_DISAGREED:
    case MessageId::BAD_PACKET:
    case MessageId::BAD_COMMANDS:
    case MessageId::PACKETS_SKIPPED:
        // Network, checksum, replay and status commands; 110 and 111 leave
        // a player for reason 9, which changes nothing.
        return Route::ENGINE;
    case MessageId::MATCH_END:
        return ends_match(message) ? Route::MANAGER : Route::ENGINE;
    case MessageId::PLAYER_QUITS:
        return player_quits(state, state.objects.get<Manager>(root), decode<PlayerQuits>(message).player)
                   ? Route::ENDS_STEP_FRAMED
                   : Route::MANAGER;
    default:
        return Route::MANAGER;
    }
}

// A command's entry in the replay's log: its payload rounded up to dwords,
// after a 12-byte head.
constexpr std::int32_t log_entry_size(std::int32_t size) { return ((size + 3) & ~3) + 12; }

// The observer hears every command the engine keeps
// (the recording's queue is the engine's); while the turn's snapshot is
// kept, it goes into the instant replay's log, the engine's own frame as a
// frame (108 as 2), unless the log is more than 95 percent full: then the
// snapshot is dropped.
void log_command(MatchStage& stage, MatchState& state, const Command& command) {
    if (MatchObserver* const observer = stage.observer(); observer != nullptr) {
        observer->pushed(command);
    }

    const std::int32_t size = command.size;
    TurnSync& sync = state.transient.sync;
    if (sync.snapshot_taken == 0) {
        return;
    }

    ReplayLog& log = state.transient.replay_log;
    const std::int32_t used = log.write >= log.read ? log.write - log.read : ReplayLog::CAPACITY - log.read + log.write;
    if (used * 100 / ReplayLog::CAPACITY > 95) {
        sync.snapshot_taken = 0;
        return;
    }

    // The check leaves more than 5 percent of the log free (3,277 bytes),
    // more than the largest entry takes (0x408 bytes and 12), so the entry
    // fits, from the start once the end has no room (the event queue's
    // full cases cannot happen here).
    assert(size >= 0 && size <= 0x408);
    const std::int32_t entry = log_entry_size(size);
    const bool wraps = log.write >= log.read && log.write + entry >= ReplayLog::CAPACITY;
    const std::int32_t offset = wraps ? 0 : log.write;
    Command logged = command;
    if (logged.id == MessageId::END_OF_INPUT) {
        logged.id = MessageId::FRAME;
    }

    log.entries.push_back({.offset = offset, .command = std::move(logged)});
    log.write = offset + entry;
}

// The scheme's forced weapon values: every step, the Super Sheep's and the
// Aqua Sheep's shot and the Sheep Launcher's sheep get a fuse of 100000
// seconds, in the match's own weapon table.
void force_sheep_fuses(MatchSetup& setup) {
    constexpr std::int32_t ENDLESS_FUSE_MS = 100000000;
    for (const Weapon kind : std::array{Weapon::SUPER_SHEEP, Weapon::AQUA_SHEEP, Weapon::SHEEP_LAUNCHER}) {
        change_weapon_settings<LaunchSettings>(weapon_def(setup, kind), [&](LaunchSettings& launch) {
            ShotConfig& sheep = kind == Weapon::SHEEP_LAUNCHER ? launch.shots.second_shot : launch.shots.first_shot;
            sheep.fuse_ms = ENDLESS_FUSE_MS;
        });
    }
}

// The start of a step's first broadcast. When input commands come before the
// frame, the manager first hears message INPUT_SCAN, and WEAPON_SCAN or TARGET_SCAN for each weapon
// selection or aim among them. Then both countdowns move one toward 0, the
// step is marked as running, and message PRE_PHYSICS goes to the manager, which runs
// the world's physics after passing it on. `current` is the command being
// taken (0 when there is none) and `rest` the queue from it on.
void start_step(MatchStage& stage, MatchState& state, ObjectId root, MessageId current, std::span<const Command> rest) {
    if (current != MessageId::FRAME) {
        stage.deliver(root, bare(MessageId::INPUT_SCAN, root));

        for (const Command& command : rest) {
            if (command.id == MessageId::SELECT_WEAPON) {
                stage.deliver(root, relabelled(message_of(command, root), MessageId::WEAPON_SCAN));
            } else if (command.id == MessageId::SET_TARGET) {
                stage.deliver(root, relabelled(message_of(command, root), MessageId::TARGET_SCAN));
            }

            if (command.id == MessageId::FRAME) {
                break;
            }
        }
    }

    FrameBlock& frame = state.data.frame;
    if (frame.frame == 0 && state.tracked) {
        state.tracked->fill({});
    }

    // The scheme's drop every 250 frames.
    if (state.settings.periodic_weapon_drops && frame.frame != 0 && static_cast<std::int32_t>(frame.frame) % 250 == 0) {
        stage.call(root, [](auto& object, MatchDelivery& delivery) {
            if constexpr (std::is_same_v<std::remove_cvref_t<decltype(object)>, Manager>) {
                drop_periodic_crates(object, delivery);
            }
        });
    }

    if (state.data.random.excluded_drop_kind_shift != 0 && (state.settings.weapon_options & 2) != 0) {
        force_sheep_fuses(state.setup);
    }

    const auto toward_zero = [](std::int32_t& countdown) {
        if (countdown > 0) {
            --countdown;
        } else if (countdown < 0) {
            ++countdown;
        }
    };
    toward_zero(frame.physics_countdown);
    toward_zero(state.transient.lose_control_timer);
    clear_focus(state);
    frame.stepping = 1;
    stage.deliver(root, bare(MessageId::PRE_PHYSICS, root));

    if (state.transient.announce_pending != 0) {
        stage.deliver(root, bare(MessageId::ANNOUNCE, root));
        log_command(stage, state, Command{.id = MessageId::ANNOUNCE});
        state.transient.announce_pending = 0;
    }
}

// The scheme's anti-lock aim, before each command is handed on: the first
// command between turns puts every worm's aim, and its shown aim, back to
// level; a command during a turn re-arms it.
void level_aim(MatchState& state) {
    if (!state.settings.anti_lock_aim) {
        return;
    }

    if (state.data.frame.turn_team != 0) {
        state.transient.aim_levelled = 0;
        return;
    }

    if (state.transient.aim_levelled != 0) {
        return;
    }

    state.transient.aim_levelled = 1;

    for (const ObjectId id : state.world.entities.slots()) {
        auto* const node = state.objects.find(id);
        if (node == nullptr || node->removed) {
            continue;
        }

        if (auto* const worm = std::get_if<Worm>(&node->kind)) {
            worm->block.aim_angle = 0x8000;
            worm->block.shown_aim_angle = 0x8000;
        }
    }
}

// Commands 0 and 2 on the engine's count of its own
// frames (EngineFrames); their status lines change nothing. A command 0
// taken before the engine ran a frame of its own queues a frame command when
// no team's worm with a player is in play now, after the step's commands
// before it: a surrender taken first has ended the turn.
void count_own_frames(MatchState& state, MessageId id) {
    EngineFrames& frames = state.transient.engine_frames;

    if (id == MessageId::CONTROL_SPACER) {
        if (frames.own == 0) {
            if (state.transient.active_teams.with_player == 0) {
                ++frames.queued;
                frames.own = -1;
            }
        } else if (frames.own >= 1) {
            frames.own = -1;
        }
    } else if (id == MessageId::FRAME && frames.own > 1) {
        frames.own = -1;
    }
}

// The kept quits are played, in team order, each
// weighed again and then taken by the manager as command 43.
void play_waiting_quits(MatchStage& stage, MatchState& state, ObjectId root) {
    open_quit_queue(state);
    PlayerPresence& presence = state.transient.presence;
    for (std::int32_t team = 1; team <= presence.quit_queue_end; ++team) {
        if (presence.quit_waiting.at(static_cast<std::size_t>(team - 1)) == 0) {
            continue;
        }

        team_quits(state, team, true);
        const std::array<std::int32_t, 1> words{team};
        log_command(stage, state, Command{.id = MessageId::SURRENDER, .payload = {team}, .size = 4});
        stage.deliver(root, Message{.id = MessageId::SURRENDER, .sender = root, .payload = words, .size = 4});
    }

    presence.quit_queue_end = 0;
}

// The sync point, as far as it changes the match. An instant replay that has
// played all its commands is over; when Space cut its slow motion short the
// manager hears message REPLAY_OVER first. A turn whose worm has acted takes its
// snapshot, and the snapshot's frame is kept for the replay. The snapshot's
// copies and checksum, the replay's reload and its pacing are the engine's.
void sync_point(MatchStage& stage, MatchState& state, ObjectId root) {
    TurnSync& sync = state.transient.sync;
    if (sync.replaying != 0 && state.local_input.queue_drained) {
        if (sync.replay_slowdown_over != 0) {
            stage.deliver(root, bare(MessageId::REPLAY_OVER, root));
        }

        sync.replaying = 0;
        sync.replay_slowdown_over = 0;
    }

    if (sync.ready != 0 && sync.snapshot_taken == 0 && sync.replaying == 0 && sync.computer_turn == 0) {
        sync.snapshot_frame = state.data.frame.frame;
        sync.snapshot_taken = 1;
        state.transient.replay_log = {};
        sync.replay_slowdown_over = 0;
    }

    sync.ready = 0;

    // A live engine arms the replay's reload.
    if (!state.settings.plays_recording && sync.replay_requested != 0 && sync.replaying == 0 &&
        sync.snapshot_taken == 0) {
        stage.emit(ReplayRequested{});
    }

    sync.replay_requested = 0;
}

// The end of a step: every child list, then every world list, loses its
// empty slots; removed objects leave the tree; the frame counter moves on;
// the sync point follows.
void finish_step(MatchStage& stage, MatchState& state, ObjectId root) {
    for (auto& node : state.objects) {
        node.children.compact();
    }

    state.world.entities.compact();

    for (SlotList& layer : state.world.layers) {
        layer.compact();
    }

    state.objects.sweep();
    state.data.frame.stepping = 0;
    ++state.data.frame.frame;
    sync_point(stage, state, root);
}

// A team of this machine's player (settings
// SettingsBlock::local_player) has a worm in play.
bool local_turn(MatchState& state) {
    const Settings& settings = state.settings;
    const std::size_t teams = std::min<std::size_t>(settings.team_count, settings.roster.size());
    for (std::size_t team = 0; team < teams; ++team) {
        if (settings.roster[team].player == settings.local_player &&
            team_record(state, static_cast<std::uint32_t>(team + 1)).active_worm != 0) {
            return true;
        }
    }

    return false;
}

// The teams still in whose player the session no
// longer has playing, and whose round's end was not noted, quit.
void quit_gone_teams(MatchState& state, const SessionPeers& peers, std::vector<Command>& commands) {
    const Settings& settings = state.settings;
    const std::size_t teams = std::min<std::size_t>(settings.team_count, settings.roster.size());
    for (std::size_t team = 0; team < teams; ++team) {
        const std::int8_t player = settings.roster[team].player;
        if (state.data.teams.teams.at(team).eliminated != 0 || player < 0) {
            continue;
        }

        const auto slot = static_cast<std::size_t>(player);
        if (slot >= SessionPeers::SLOTS) {
            state.unported.note("a team's player past the session's thirteen");
            continue;
        }

        if (!peers.playing[slot] && state.transient.presence.leave_noted[slot] == 0) {
            commands.push_back(
                Command{.id = MessageId::SURRENDER, .payload = {static_cast<std::int32_t>(team + 1)}, .size = 4});
        }
    }
}

// The engine's step's own pop: while the instant replay plays, the engine's
// queue is the replay log, and each command it takes moves the read past its
// entry; the last one empties the ring, write and read back to 0. The log
// never wraps while it fills (it starts empty, and a log more than 95
// percent full drops the snapshot), so its entries lie one after another
// from the start.
void pop_replay_log(ReplayLog& log, const Command& command) {
    log.read += log_entry_size(command.size);

    if (log.read < log.write) {
        return;
    }

    log.write = 0;
    log.read = 0;
}

}  // namespace

std::size_t step(MatchState& state, std::span<const Command> commands, const LocalInput& input,
                 MatchObserver* observer) {
    state.local_input = input;

    if (input.cursor) {
        state.transient.cursor = *input.cursor;
    }

    TurnSync& sync = state.transient.sync;
    if (input.slowdown_ended && sync.replaying != 0) {
        sync.replay_slowdown_over = 1;
    }

    MatchStage stage(state.objects, state, observer);
    const ObjectId root = state.objects.root();

    // The display's ticks since the last step.
    for (std::int32_t tick = 0; tick < input.display_ticks; ++tick) {
        stage.deliver(root, bare(MessageId::PRESENTATION, root));
    }

    bool started = false;
    std::size_t taken = commands.size();
    bool framed = false;
    // Whether the round's end has begun, and the engine takes no frame of
    // its own: a played recording's, once it has (the engine's step: its
    // phase is 4).
    bool ending = input.engine_frame_held;
    bool frame_held = input.engine_frame_held;
    // The commands come from the replay log while the replay plays.
    const bool from_log = sync.replaying != 0;
    // A frame command a command 0 queued waits at the end of the engine's
    // queue: once the step has taken the commands before it, the engine pops
    // it rather than run a frame of its own.
    EngineFrames& frames = state.transient.engine_frames;
    const Command queued_frame{.id = MessageId::FRAME};

    for (std::size_t index = 0;; ++index) {
        const bool from_queue = index >= commands.size();
        if (from_queue && frames.queued == 0) {
            break;
        }

        if (from_queue) {
            --frames.queued;
        }

        const Command& command = from_queue ? queued_frame : commands[index];
        const std::span<const Command> rest = from_queue ? std::span(&queued_frame, 1) : commands.subspan(index);

        if (from_log) {
            pop_replay_log(state.transient.replay_log, command);
        }

        // A team's quit skips the queue and the assumption's checks.
        if (command.id != MessageId::SURRENDER) {
            if (state.transient.presence.quit_queue_end != 0) {
                if (!started) {
                    start_step(stage, state, root, command.id, rest);
                    started = true;
                }

                play_waiting_quits(stage, state, root);
            }

            check_end_assumption(state, command);
        }

        if (command.id != MessageId::END_OF_INPUT) {
            level_aim(state);
        }

        const Route route = route_of(command, state, root);
        count_own_frames(state, command.id);

        // A peer's end of the match the manager takes begins the round's end
        // unless it has begun.
        if (command.id == MessageId::MATCH_END && route == Route::MANAGER && !ending) {
            ending = true;
            frame_held = state.settings.plays_recording;
            round_end_message(stage, state, root);
        }

        if (route == Route::ENDS_STEP || input.ends_after == index) {
            // The engine's step returns with no frame; the commands after it
            // wait for the engine's next step.
            state.local_input = {};
            return index + 1;
        }

        if (route == Route::ENDS_STEP_FRAMED) {
            // The engine's own frame follows; the commands after it wait
            // for the engine's next step.
            taken = index + 1;
            break;
        }

        if (route == Route::MANAGER) {
            if (!started) {
                start_step(stage, state, root, command.id, rest);
                started = true;
            }

            // WORMHEAD's hidden turn may refuse the key (a hidden move's
            // weapon that is no moving tool, or the move and shoot's left-out
            // weapons), which can change the match; it is kept either way, so
            // a played recording comes to the same refusal.
            const bool held_back = refused_in_hidden_move(stage, state, command);
            log_command(stage, state, command);
            if (!held_back) {
                stage.deliver(root, message_of(command, root));
            }
        }

        if (command.id == MessageId::FRAME) {
            taken = std::min(index + 1, commands.size());
            framed = true;
            break;
        }
    }

    if (!framed) {
        if (!started) {
            start_step(stage, state, root, taken == 0 ? MessageId{} : commands[taken - 1].id, {});
        }

        // The engine's own frame: logged after it runs.
        if (!frame_held) {
            stage.deliver(root, Message{.id = MessageId::FRAME, .sender = root});
            log_command(stage, state, Command{.id = MessageId::END_OF_INPUT});
        }
    }

    finish_step(stage, state, root);
    state.local_input = {};
    return taken;
}

void before_recorded_step(MatchState& state) {
    const Settings& settings = state.settings;
    const bool due =
        !settings.plays_recording || (settings.recorded_online && state.transient.active_teams.with_player == 0);
    if (due) {
        static_cast<void>(produce_input(state));
    }
}

void begin_round_end(MatchState& state, MatchObserver* observer) {
    MatchStage stage(state.objects, state, observer);
    round_end_message(stage, state, state.objects.root());
}

std::vector<Command> produce_input(MatchState& state, const SessionPeers& peers) {
    std::vector<Command> commands;

    if (state.setup.network && local_turn(state)) {
        quit_gone_teams(state, peers, commands);
    }

    ManagerTurnBlock& turn = state.objects.get<Manager>(state.objects.root()).turn;
    if (turn.drop_falling == 0 || turn.drop_announced == 0) {
        return commands;
    }

    turn.drop_announced = 0;

    if (state.settings.plays_recording && state.settings.recorded_online) {
        state.transient.announce_pending = 1;
        return commands;
    }

    commands.push_back(Command{.id = MessageId::ANNOUNCE});
    return commands;
}

}  // namespace wh::sim

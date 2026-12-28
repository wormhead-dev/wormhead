// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/controls/commands/match_input.hh>

#include <commands/panel.hh>
#include <commands/producers.hh>
#include <engine/chat.hh>
#include <engine/engine_keys.hh>

#include <wh/sim/teams/cursor_view.hh>

#include <algorithm>
#include <bit>
#include <cassert>
#include <cstddef>
#include <type_traits>
#include <utility>
#include <variant>
#include <vector>

namespace wh::controls {

namespace {

template <typename T, typename Variant>
inline constexpr bool ALTERNATIVE_OF = false;
template <typename T, typename... Ts>
inline constexpr bool ALTERNATIVE_OF<T, std::variant<Ts...>> = (std::is_same_v<T, Ts> || ...);

[[nodiscard]] const sim::Team* find_team(const sim::MatchState& match, std::int32_t team) {
    for (const auto& node : match.objects) {
        const auto* object = std::get_if<sim::Team>(&node.kind);
        if (!node.removed && object != nullptr && object->block.team == team) {
            return object;
        }
    }

    return nullptr;
}

}  // namespace

MatchInput::MatchInput(ActionReader reader)
    : reader_(std::move(reader))
    , manager_keyboard_(focus_.keyboard.acquire(MANAGER_PRIORITY))
    , manager_pointer_(focus_.pointer.acquire(MANAGER_POINTER_PRIORITY)) {
    bind_pointer();
}

void MatchInput::set_bindings(BindingSet bindings) {
    reader_.set_bindings(std::move(bindings));
    bind_pointer();
}

void MatchInput::bind_pointer() {
    // The mouse's own buttons, but where the bindings have them, and the
    // controls the bindings stand in for them.
    const auto stand_ins = [this](PointerButton button, MouseButton mouse, Action action) {
        std::vector<Control> controls;
        if (!mouse_bound_) {
            controls.emplace_back(mouse);
        }

        for (const Trigger& trigger : reader_.bindings().triggers(action)) {
            if (!std::ranges::contains(controls, trigger.control)) {
                controls.push_back(trigger.control);
            }
        }

        pointer_.set_controls(button, std::move(controls));
    };
    stand_ins(PointerButton::PRIMARY, MouseButton::LEFT, Action::POINTER_PRIMARY);
    stand_ins(PointerButton::SECONDARY, MouseButton::RIGHT, Action::POINTER_SECONDARY);
    stand_ins(PointerButton::TERTIARY, MouseButton::MIDDLE, Action::POINTER_TERTIARY);
}

ProduceContext MatchInput::context(const sim::MatchState& match, Devices& devices,
                                   std::vector<sim::Command>& commands) {
    return ProduceContext{.match = match,
                          .devices = devices,
                          .reader = reader_,
                          .pointer = pointer_,
                          .focus = focus_,
                          .cursor = cursor_,
                          .player = player(match),
                          .playback = playback(match),
                          .away = away_,
                          .commands = commands,
                          .unported = unported_,
                          .panel = panel_,
                          .cues = cues_,
                          .panel_chose = panel_chose_,
                          .actions = actions_,
                          .probes = probes_,
                          .own_panel = own_panel_};
}

void MatchInput::set_mouse_bound(bool bound) {
    mouse_bound_ = bound;
    bind_pointer();
}

void MatchInput::follow_panel(const WeaponPanel& panel) { keep_panel_context(reader_, panel, own_panel_); }

void MatchInput::set_own_panel(bool own) {
    if (own == own_panel_) {
        return;
    }

    own_panel_ = own;

    if (own) {
        keep_panel_context(reader_, panel_, own_panel_);
    } else {
        // The full stack again: every context live, none capturing.
        reader_.contexts().push(Context::PANEL);
    }
}

void MatchInput::react_panel(const sim::MatchState& match, const sim::Team& team, bool local,
                             const TeamReaction& reaction) {
    const std::int32_t number = team.block.team;
    std::visit(
        [&](const auto& event) {
            using Event = std::decay_t<decltype(event)>;

            if constexpr (std::is_same_v<Event, sim::TurnStarts>) {
                // Message TURN_STARTS: a spectator's panel shows the turn's alliance;
                // this machine's player's follows its team.
                if (player(match) == sim::SPECTATOR_PLAYER) {
                    panel_.show_alliance(match.settings.roster[static_cast<std::size_t>(number - 1)].alliance);
                    panel_.mark_stale();
                } else if (local) {
                    panel_.set_team(match, number);
                    panel_.mark_stale();
                }
            } else if constexpr (std::is_same_v<Event, sim::TurnEnds>) {
                // Message TURN_ENDS.
                panel_.mark_stale();

                if (local) {
                    panel_.clear_team();
                }
            } else if constexpr (std::is_same_v<Event, sim::WeaponChosen>) {
                // Message SELECT_WEAPON: a player's choice closes the panel it came from.
                if (panel_.team() == number && panel_.open() && event.announce != 0) {
                    panel_.close(focus_.pointer);
                }
            } else if constexpr (std::is_same_v<Event, sim::CrateCollected>) {
                // Message CRATE_COLLECTED: the stock may have grown.
                panel_.mark_stale();
            } else if constexpr (std::is_same_v<Event, sim::WeaponUsed>) {
                // Message WEAPON_USED: a placement owed its ammo.
                if (event.repeats_pending != 0 && event.burst_shots > 1) {
                    panel_.mark_stale();
                }
            }
        },
        reaction);
}

TeamInput& MatchInput::team(std::int32_t team) {
    assert(team >= 1 && team <= static_cast<std::int32_t>(TEAM_SLOTS));
    return teams_[static_cast<std::size_t>(team - 1)];
}

void MatchInput::on_event(const sim::MatchEvent& event) noexcept {
    std::visit(
        [this](const auto& value) {
            using Event = std::decay_t<decltype(value)>;

            if constexpr (ALTERNATIVE_OF<Event, TeamReaction>) {
                reactions_.emplace_back(TeamReaction(value));
            } else if constexpr (std::is_same_v<Event, sim::LocalRequestTaken>) {
                reactions_.emplace_back(value);
            }
        },
        event);
}

void MatchInput::chat_line_resized() {
    chat_.first_shown = 0;
    scroll_to_cursor(chat_, chat_host_);
}

bool MatchInput::menu_key(Devices& devices) { return reader_.pressed_once(devices, Action::PAUSE_MENU); }

bool MatchInput::menu_back(Devices& devices) { return reader_.pressed_once(devices, Action::MENU_BACK); }

bool MatchInput::would_press(const Devices& devices, Action action) const {
    ActionReader reader = reader_;
    Devices copy = devices;
    return reader.pressed_once(copy, action);
}

// The round end's request and the instant replay's keys, the input's part: each
// asks only while its keyboard place is on top; the step checks the rest.
sim::LocalInput MatchInput::local_input(const sim::MatchState& match, const Devices& devices) const {
    sim::LocalInput input;

    for (const auto& node : match.objects) {
        const auto* team = std::get_if<sim::Team>(&node.kind);
        if (node.removed || team == nullptr || team->block.has_turn == 0 || team->block.team < 1 ||
            team->block.team > static_cast<std::int32_t>(TEAM_SLOTS) ||
            (only_team_ && team->block.team != *only_team_)) {
            continue;
        }

        const FocusHandle keyboard = teams_[static_cast<std::size_t>(team->block.team - 1)].keyboard;
        if (keyboard.held() && focus_.keyboard.on_top(keyboard)) {
            input.team_replay_key = would_press(devices, Action::INSTANT_REPLAY);
        }
    }

    input.slowdown_ended = slowdown_ended_ == match.data.frame.frame;

    if (focus_.keyboard.on_top(manager_keyboard_)) {
        if (match.transient.sync.replaying != 0) {
            input.skip_key = would_press(devices, Action::SKIP_REPLAY);
        } else {
            input.manager_replay_key = would_press(devices, Action::INSTANT_REPLAY);
        }
    }

    // The cursor as this machine's moves left it; a played recording's moves
    // are the match's alone.
    if (!match.settings.plays_recording) {
        input.cursor = sim::MatchCursor{.x = math::Fixed::from_raw(cursor_.x), .y = math::Fixed::from_raw(cursor_.y)};
    }

    return input;
}

// A team's reactions, the parts this machine's input keeps.
void MatchInput::react(const sim::MatchState& match, Devices& devices, const Reaction& reaction) {
    if (const auto* taken = std::get_if<sim::LocalRequestTaken>(&reaction)) {
        // The step asked, and took the press, as WA.exe's query does.
        static_cast<void>(reader_.pressed_once(
            devices, taken->request == sim::LocalRequest::SKIP_KEY ? Action::SKIP_REPLAY : Action::INSTANT_REPLAY));
        return;
    }

    const auto& event_now = std::get<TeamReaction>(reaction);
    const std::int32_t number = std::visit([](const auto& event) { return event.team; }, event_now);
    const sim::Team* team = find_team(match, number);
    if (team == nullptr || number < 1 || number > static_cast<std::int32_t>(TEAM_SLOTS)) {
        return;
    }

    // The controls of one team alone keep their focus and their cursor through
    // what the player's other teams do; only their panel's stock may change.
    if (only_team_ && number != *only_team_) {
        panel_.mark_stale();
        return;
    }

    TeamInput& input = teams_[static_cast<std::size_t>(number - 1)];
    const bool local = team->block.player == player(match);
    std::vector<sim::Command> none;
    ProduceContext here = context(match, devices, none);
    std::visit(
        [&](const auto& event) {
            using Event = std::decay_t<decltype(event)>;

            if constexpr (std::is_same_v<Event, sim::TurnStarts>) {
                // Message TURN_STARTS: the team's places are taken as its worm starts,
                // whatever it held before.
                if (local) {
                    input.keyboard = focus_.keyboard.acquire(TEAM_PRIORITY);
                    input.turn = focus_.turn.acquire(TEAM_PRIORITY);
                    reset_latches(here, input);
                }
            } else if constexpr (std::is_same_v<Event, sim::WormFree>) {
                // Message WORM_FREE: the places it lacks.
                if (local) {
                    if (!input.keyboard.held()) {
                        input.keyboard = focus_.keyboard.acquire(TEAM_PRIORITY);
                        reset_latches(here, input);
                    }

                    if (!input.turn.held()) {
                        input.turn = focus_.turn.acquire(TEAM_PRIORITY);
                    }
                }
            } else if constexpr (std::is_same_v<Event, sim::TurnEnds>) {
                // Message TURN_ENDS: the keyboard's and the turn's places given up.
                focus_.keyboard.release(input.keyboard);
                focus_.turn.release(input.turn);
            } else if constexpr (std::is_same_v<Event, sim::CursorTaken>) {
                // The cursor starts over the worm; this machine's team aims
                // with it and takes the pointer.
                if (event.awaiting_spawn) {
                    cursor_.y = std::min(cursor_.y, event.y);
                } else {
                    cursor_.x = event.x;
                    cursor_.y = event.y;
                }

                if (local) {
                    input.aims_with_cursor = true;

                    if (!input.pointer.held()) {
                        input.pointer = focus_.pointer.acquire(TEAM_PRIORITY);
                    }
                }
            } else if constexpr (std::is_same_v<Event, sim::CursorKeptInView>) {
                // The choice of the Girder or the Bridge kit keeps this
                // machine's cursor where the picture fits, whichever team chose
                // it.
                const sim::CursorPoint moved = sim::kept_in_view(event, {.x = cursor_.x, .y = cursor_.y});
                cursor_.x = moved.x;
                cursor_.y = moved.y;
            } else if constexpr (std::is_same_v<Event, sim::CursorReleased>) {
                focus_.pointer.release(input.pointer);
                input.aims_with_cursor = false;
            } else if constexpr (std::is_same_v<Event, sim::CursorPlaced>) {
                // Message AIM_POSITION, and SET_TARGET's Teleport.
                cursor_.x = event.x;
                cursor_.y = event.y;

                if (event.place_when_ready) {
                    input.place_when_ready = true;
                }
            } else if constexpr (std::is_same_v<Event, sim::DetonateQueued>) {
                // Message DETONATE_OWED: a cluster shot went off early, and the team's
                // next production detonates without the fire key.
                input.detonate_requested = true;
            }
        },
        event_now);
    react_panel(match, *team, local, event_now);
}

void MatchInput::settle(const sim::MatchState& match, Devices& devices) {
    if (!started_) {
        // As the match is set up: the cursor in the map's middle, and sent from
        // there.
        cursor_.x = std::bit_cast<std::int32_t>(std::bit_cast<std::uint32_t>(match.setup.map_width) << 16U) / 2;
        cursor_.y = std::bit_cast<std::int32_t>(std::bit_cast<std::uint32_t>(match.setup.map_height) << 16U) / 2;
        cursor_.sent_x = cursor_.x;
        cursor_.sent_y = cursor_.y;
        // The panel is built at the end of the match's setup.
        panel_.start(match, player(match), playback(match), line_height_);
        started_ = true;
    }

    if (!settled_) {
        unported_.clear();
        settled_ = true;
    }

    for (const Reaction& reaction : reactions_) {
        react(match, devices, reaction);
    }

    reactions_.clear();
    // The match may have closed the panel.
    keep_panel_context(reader_, panel_, own_panel_);
}

std::vector<sim::Command> MatchInput::produce(const sim::MatchState& match, Devices& devices) {
    settle(match, devices);
    settled_ = false;
    std::vector<sim::Command> commands;
    ProduceContext here = context(match, devices, commands);

    for (const auto& node : match.objects) {
        const auto* team = std::get_if<sim::Team>(&node.kind);
        if (node.removed || team == nullptr || team->block.team < 1 ||
            team->block.team > static_cast<std::int32_t>(TEAM_SLOTS) ||
            (only_team_ && team->block.team != *only_team_)) {
            continue;
        }

        produce_team(here, *team, teams_[static_cast<std::size_t>(team->block.team - 1)]);
    }

    return commands;
}

// A displayed frame: message DISPLAY_FRAME to the manager, which hands it to the teams
// before its own turn at the panel, then 131 to the teams unless an instant
// replay plays or the engine plays fast.
void MatchInput::frame(const sim::MatchState& match, Devices& devices, const EngineFrame& engine) {
    settle(match, devices);
    // The frame's commands are the chat's.
    ProduceContext here = context(match, devices, chat_messages_);
    EngineInput keys{.chat = chat_,
                     .camera_held = camera_held_,
                     .camera_tracking = camera_tracking_,
                     .slowdown_ended = slowdown_ended_,
                     .host = chat_host_};
    hold_camera(here, keys);

    // A network match's open line, before the frame's messages.
    if (engine.online && chat_.open && engine.phase != CHAT_WAITING_PHASE) {
        chat_frame(here, engine, keys);
    }

    // 132.
    for (const auto& node : match.objects) {
        const auto* team = std::get_if<sim::Team>(&node.kind);
        if (!node.removed && team != nullptr && (!only_team_ || team->block.team == *only_team_)) {
            team_frame(here, *team);
        }
    }

    produce_manager_panel(here, manager_pointer_);
    panel_.update(match, player(match), playback(match), engine.elapsed);
    energy_bars_key(here);

    // 131.
    if (match.transient.sync.replaying == 0 && !engine.plays_back) {
        for (const auto& node : match.objects) {
            const auto* team = std::get_if<sim::Team>(&node.kind);
            if (node.removed || team == nullptr || team->block.team < 1 ||
                team->block.team > static_cast<std::int32_t>(TEAM_SLOTS) ||
                (only_team_ && team->block.team != *only_team_)) {
                continue;
            }

            team_cursor_frame(here, *team, teams_[static_cast<std::size_t>(team->block.team - 1)], engine.step_state);
        }
    }

    // 130, then the engine's keys.
    pan_camera(here, engine, keys, manager_pointer_);
    engine_keys(here, engine, keys);
}

}  // namespace wh::controls

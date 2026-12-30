// SPDX-License-Identifier: GPL-3.0-or-later
// wh-input-replay: a replay's players' input through wh-controls. A replay
// keeps the commands its players' input made, not their keys; this tool plays
// the replay through wh-match-engine, as wh-sim-replay does
// (wh::match_engine::ReplaySteps), and before each step works out the keys,
// clicks and pointer motion that would make the step's input commands for the
// team whose turn it is, hands them to wh-controls playing that team's player,
// and compares what wh-controls makes with what the replay holds, command for
// command.
//
//   wh-input-replay [--game-dir DIR] [--max-steps N] [--show N] [--trace FROM TO] FILE.WAgame|DIRECTORY...
//
// The game's folder is --game-dir's, else WA_GAME_DIR's, else the current
// folder.
//
// The keys are worked out from the commands, so a step can match only where
// the producers make the commands from such keys as WA.exe does. Steps the
// tool cannot work keys out for are counted apart: a weapon chosen from the
// panel, a computer team's turn and an away player's commands. In an online
// game a player's commands may reach the stream later than the state
// they were made in, which the tool reports as mismatches too.
#include <wh/controls/commands/match_input.hh>
#include <wh/controls/profile/wa_bindings.hh>
#include <wh/filesystem/game_folder.hh>
#include <wh/match_engine/engine.hh>
#include <wh/match_engine/engine_options.hh>
#include <wh/match_engine/replay_steps.hh>
#include <wh/match_engine/step_feed.hh>
#include <wh/match_setup/game_schemes.hh>
#include <wh/match_setup/match_setup.hh>
#include <wh/match_setup/replay_map.hh>
#include <wh/match_setup/replay_request.hh>
#include <wh/protocol/wagame.hh>
#include <wh/protocol/wagame_header.hh>
#include <wh/sim/match.hh>

#include <algorithm>
#include <array>
#include <charconv>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <format>
#include <fstream>
#include <iostream>
#include <iterator>
#include <optional>
#include <print>
#include <span>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <variant>
#include <vector>

namespace {

namespace fs = std::filesystem;
namespace wagame = wh::protocol::wagame;
namespace sim = wh::sim;
using namespace wh::controls;
using sim::MessageId;

std::vector<std::uint8_t> file_bytes(const fs::path& path) {
    std::ifstream in(path, std::ios::binary);
    std::vector<std::uint8_t> bytes;
    std::ranges::transform(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>(),
                           std::back_inserter(bytes), [](char byte) { return static_cast<std::uint8_t>(byte); });
    return bytes;
}

// Word `index` of a command: 0 past the words it carries, as the match reads
// a message's words (wh::sim::decode).
std::int32_t word(const sim::Command& command, std::size_t index) {
    return index < command.payload.size() ? command.payload[index] : 0;
}

bool input_command(MessageId id) {
    switch (id) {
    case MessageId::AIM_POSITION:
    case MessageId::SET_TARGET_HANDLE:
    case MessageId::SET_CURSOR_WAY:
    case MessageId::ARM_POSITION_LOCK:
    case MessageId::WALK_LEFT:
    case MessageId::WALK_RIGHT:
    case MessageId::AIM_UP:
    case MessageId::AIM_DOWN:
    case MessageId::JUMP:
    case MessageId::BACKFLIP:
    case MessageId::FIRE:
    case MessageId::FIRE_RELEASED:
    case MessageId::DETONATE:
    case MessageId::STEER_LEFT:
    case MessageId::STEER_RIGHT:
    case MessageId::SET_FUSE:
    case MessageId::SET_COUNT:
    case MessageId::SET_BOUNCE:
    case MessageId::SET_TARGET:
    case MessageId::SELECT_WEAPON:
    case MessageId::NEXT_WORM:
    case MessageId::LOCK_FACING:
        return true;
    default:
        return false;
    }
}

std::string describe(std::span<const sim::Command> commands) {
    std::string text;

    for (const sim::Command& command : commands) {
        text += std::format("{}[", static_cast<int>(command.id));

        for (std::size_t index = 0; index < command.payload.size(); ++index) {
            text += std::format("{}{}", index == 0 ? "" : " ", command.payload[index]);
        }

        text += "] ";
    }

    return text.empty() ? "none" : text;
}

const sim::Team* turn_team(const sim::MatchState& state) {
    for (const auto& node : state.objects) {
        const auto* team = std::get_if<sim::Team>(&node.kind);
        if (!node.removed && team != nullptr && team->block.has_turn != 0) {
            return team;
        }
    }

    return nullptr;
}

const sim::Worm* turn_worm(const sim::MatchState& state, const sim::Team& team) {
    const sim::StreamKeys wanted{.first = static_cast<std::uint8_t>(16 * team.block.team + team.block.worm),
                                 .second = static_cast<std::uint8_t>(std::to_underlying(sim::RegistryKind::WORM))};
    const sim::Worm* found = nullptr;

    for (const auto& node : state.objects) {
        const auto* worm = std::get_if<sim::Worm>(&node.kind);
        if (!node.removed && worm != nullptr && worm->keys == wanted) {
            found = worm;
        }
    }

    return found;
}

constexpr std::array DIGIT_KEYS{Key::DIGIT_0, Key::DIGIT_1, Key::DIGIT_2, Key::DIGIT_3, Key::DIGIT_4,
                                Key::DIGIT_5, Key::DIGIT_6, Key::DIGIT_7, Key::DIGIT_8, Key::DIGIT_9};

// Where a pick from the weapon panel is.
enum class PanelStage : std::uint8_t {
    NONE,      // no pick under way
    OPENING,   // the right button opens the panel this step
    POINTING,  // the pointer moves over the weapon
    CLICKING,  // the left button picks it
    CLICKED,   // the pick's command is due
};

// What the tool keeps between steps of the keys it made up.
struct Hands {
    std::vector<Key> tapped;     // pressed for one step
    std::optional<Key> fire;     // the fire key, held from a fire until its release
    bool clicked = false;        // the left button, down for one step
    bool right_clicked = false;  // the right button, down for one step
    // A 17 at the cursor's own place: the pointer moved and back within the
    // step, a pixel out before the displayed frame and back after it; out
    // toward the map's middle, so no clamp at its sides takes the pixel.
    std::int32_t wiggle = 0;
    // A weapon to pick from the panel: opened one step, the pointer moved to
    // it the next, clicked the one after.
    sim::Weapon panel_weapon = sim::Weapon::NONE;
    PanelStage panel_stage = PanelStage::NONE;
};

// How the keys choose a weapon: a function key, a click, or only the panel.
enum class Choice : std::uint8_t {
    KEY,
    CLICK,
    PANEL
};

struct Chooser {
    Choice choice = Choice::PANEL;
    Key key = Key::NONE;
};

constexpr std::array HELD_KEYS{Key::LEFT, Key::RIGHT, Key::UP, Key::DOWN, Key::LEFT_SHIFT};

void key(Devices& devices, Key which, bool down) {
    static_cast<void>(devices.apply(KeyEvent{.key = which, .down = down}));
}

void press(Devices& devices, Hands& hands, Key which) {
    if (devices.down(which)) {
        key(devices, which, false);
    }

    key(devices, which, true);

    if (hands.fire != which) {
        hands.tapped.push_back(which);
    }
}

enum class Made : std::uint8_t {
    KEYS,
    PANEL,
    COMPUTER,
    UNPORTED,
    NONE
};

constexpr std::array GROUP_KEYS_FOR_CHOICE{Key::GRAVE, Key::F1, Key::F2, Key::F3,  Key::F4,  Key::F5, Key::F6,
                                           Key::F7,    Key::F8, Key::F9, Key::F10, Key::F11, Key::F12};

// How a player chooses `weapon` now: the function key that cycles to it, or a
// click that chooses the weapon in hand again (tried on copies of the input).
Chooser chooser(const sim::MatchState& state, const MatchInput& input, const Devices& devices, sim::Weapon weapon) {
    const auto chooses = [&](const auto& act) {
        MatchInput trial = input;
        Devices hands_on = devices;
        act(hands_on);
        const std::vector<sim::Command> made_now = trial.produce(state, hands_on);
        return std::ranges::any_of(made_now, [&](const sim::Command& made_command) {
            return made_command.id == MessageId::SELECT_WEAPON && sim::weapon_kind(word(made_command, 2)) == weapon;
        });
    };

    for (const Key which : GROUP_KEYS_FOR_CHOICE) {
        if (chooses([&](Devices& on) {
                if (on.down(which)) {
                    key(on, which, false);
                }

                key(on, which, true);
            })) {
            return {.choice = Choice::KEY, .key = which};
        }
    }

    if (chooses([](Devices& on) {
            static_cast<void>(on.apply(PointerButtonEvent{.button = MouseButton::LEFT, .down = true}));
        })) {
        return {.choice = Choice::CLICK};
    }

    return {};
}

// The panel's next stage for its weapon: opened, the pointer moved over the
// weapon (found on a copy of the input after a frame), clicked.
void panel_stage(const sim::MatchState& state, MatchInput& input, Devices& devices, Hands& hands) {
    if (hands.panel_stage == PanelStage::OPENING) {
        static_cast<void>(devices.apply(PointerButtonEvent{.button = MouseButton::RIGHT, .down = true}));
        hands.right_clicked = true;
        hands.panel_stage = PanelStage::POINTING;
        return;
    }

    if (hands.panel_stage == PanelStage::POINTING) {
        MatchInput trial = input;
        Devices hands_on = devices;
        trial.frame(state, hands_on, {});
        const WeaponPanel& panel = trial.panel();
        const WeaponGrid& grid = panel.grid();
        for (std::int32_t row = 0; row < grid.row_count; ++row) {
            for (std::int32_t column = 0; column < grid.column_count; ++column) {
                if (grid.cells[static_cast<std::size_t>(row)][static_cast<std::size_t>(column)] != hands.panel_weapon) {
                    continue;
                }

                const auto middle = panel.cell_center({.column = column, .row = row});
                static_cast<void>(devices.apply(PointerMotion{.dx = (middle[0] >> 16) - (panel.cursor_x() >> 16),
                                                              .dy = (middle[1] >> 16) - (panel.cursor_y() >> 16)}));
                hands.panel_stage = PanelStage::CLICKING;
                return;
            }
        }

        hands.panel_stage = PanelStage::NONE;
        return;
    }

    if (hands.panel_stage == PanelStage::CLICKING) {
        static_cast<void>(devices.apply(PointerButtonEvent{.button = MouseButton::LEFT, .down = true}));
        hands.clicked = true;
        hands.panel_stage = PanelStage::CLICKED;
    }
}

// The record of the worm whose turn `team` has, if it names one.
const sim::WormRecord* worm_record(const sim::MatchState& state, const sim::Team& team) {
    const auto& teams = state.data.teams.teams;
    const auto team_index = static_cast<std::size_t>(team.block.team) - 1;
    const auto worm_index = static_cast<std::size_t>(team.block.worm) - 1;
    if (team_index >= teams.size() || worm_index >= teams[team_index].worms.size()) {
        return nullptr;
    }

    return &teams[team_index].worms[worm_index];
}

// The keys, the pointer and the buttons that make `expected` for `team`.
Made make_up(const sim::MatchState& state, const sim::Team& team, MatchInput& input, Devices& devices, Hands& hands,
             std::span<const sim::Command> expected) {
    for (const Key which : hands.tapped) {
        key(devices, which, false);
    }

    hands.tapped.clear();

    if (hands.clicked) {
        static_cast<void>(devices.apply(PointerButtonEvent{.button = MouseButton::LEFT, .down = false}));
        hands.clicked = false;
    }

    if (hands.right_clicked) {
        static_cast<void>(devices.apply(PointerButtonEvent{.button = MouseButton::RIGHT, .down = false}));
        hands.right_clicked = false;
    }

    panel_stage(state, input, devices, hands);
    std::array<bool, 5> held{};

    if (team.block.player < 0) {
        return expected.empty() ? Made::NONE : Made::COMPUTER;
    }

    const sim::Worm* worm = turn_worm(state, team);
    const sim::WormRecord* record = worm_record(state, team);
    const sim::WormState record_state = record != nullptr ? record->control_state : sim::WormState::IDLE;
    const auto entity_state =
        worm != nullptr ? static_cast<sim::WormState>(worm->entity.block.state) : sim::WormState::IDLE;
    const bool swapped = sim::keeps_weapon_control(record_state);
    const bool held_swapped =
        sim::keeps_weapon_control(entity_state) || (worm != nullptr && worm->block.rope_used != 0);
    Made made = Made::KEYS;
    bool targeted = false;

    for (const sim::Command& command : expected) {
        switch (command.id) {
        case MessageId::WALK_LEFT:
        case MessageId::STEER_LEFT:
            held[0] = true;
            break;
        case MessageId::WALK_RIGHT:
        case MessageId::STEER_RIGHT:
            held[1] = true;
            break;
        case MessageId::AIM_UP:
            held[2] = true;
            break;
        case MessageId::AIM_DOWN:
            held[3] = true;
            break;
        case MessageId::LOCK_FACING:
            held[4] = true;
            break;
        case MessageId::JUMP:
            press(devices, hands, swapped ? Key::SPACE : Key::RETURN);
            break;
        case MessageId::BACKFLIP:
            press(devices, hands, Key::BACKSPACE);
            break;
        case MessageId::FIRE:
            if (targeted) {
                break;  // the click's
            }

            hands.fire = swapped ? Key::RETURN : Key::SPACE;
            press(devices, hands, *hands.fire);
            break;
        case MessageId::FIRE_RELEASED:
            if (hands.fire) {
                key(devices, *hands.fire, false);
                hands.fire.reset();
            }

            break;
        case MessageId::DETONATE:
            press(devices, hands, held_swapped ? Key::RETURN : Key::SPACE);
            break;
        case MessageId::NEXT_WORM:
            press(devices, hands, Key::TAB);
            break;
        case MessageId::ARM_POSITION_LOCK:
            press(devices, hands, Key::T);
            break;
        case MessageId::SET_FUSE: {
            // The fuse less one second: the 0 key gives -1.
            const std::int32_t digit = std::clamp(word(command, 2), -1, 8) + 1;
            press(devices, hands, DIGIT_KEYS[static_cast<std::size_t>(digit)]);
            break;
        }
        case MessageId::SET_COUNT:
            press(devices, hands, DIGIT_KEYS[static_cast<std::size_t>(std::max(word(command, 2), 0) % 10)]);
            break;
        case MessageId::SET_BOUNCE:
            press(devices, hands, word(command, 2) == std::to_underlying(sim::Bounce::LOW) ? Key::MINUS : Key::EQUALS);
            break;
        case MessageId::SET_CURSOR_WAY:
            press(devices, hands, word(command, 1) < 0 ? Key::LEFT : Key::RIGHT);
            break;
        case MessageId::SET_TARGET_HANDLE: {
            const std::int32_t shape = team.unhashed.target_handle;
            const std::int32_t next = word(command, 1);
            press(devices, hands, next == shape + 1 || (shape >= 18 && next <= 1) ? Key::RIGHT : Key::LEFT);
            break;
        }
        case MessageId::AIM_POSITION: {
            const Cursor& cursor = input.cursor();
            const std::int32_t dx = word(command, 1) - (cursor.x >> 16);
            const std::int32_t dy = word(command, 2) - (cursor.y >> 16);
            if (dx == 0 && dy == 0) {
                const std::int32_t middle = (state.setup.map_left.raw() / 2 + state.setup.map_right.raw() / 2) >> 16;
                hands.wiggle = (cursor.x >> 16) > middle ? -1 : 1;
                static_cast<void>(devices.apply(PointerMotion{.dx = hands.wiggle, .dy = 0}));
            } else {
                static_cast<void>(devices.apply(PointerMotion{.dx = dx, .dy = dy}));
            }

            break;
        }
        case MessageId::SET_TARGET:
            targeted = true;

            if (!(input.team(team.block.team).place_when_ready && record_state == sim::WormState::AWAITING_SPAWN)) {
                // The cursor's last move before the click, which no 17
                // reported: the target's pixels, x in the low half.
                const Cursor& cursor = input.cursor();
                const auto packed = static_cast<std::uint32_t>(word(command, 2));
                const std::int32_t target_x = static_cast<std::int16_t>(packed & 0xFFFFU);
                const std::int32_t target_y = static_cast<std::int16_t>(packed >> 16U);
                static_cast<void>(
                    devices.apply(PointerMotion{.dx = target_x - (cursor.x >> 16), .dy = target_y - (cursor.y >> 16)}));
                static_cast<void>(devices.apply(PointerButtonEvent{.button = MouseButton::LEFT, .down = true}));
                hands.clicked = true;
            }

            break;
        case MessageId::SELECT_WEAPON: {
            // A function key that cycles to the weapon, a click that chooses
            // the weapon in hand again, or the panel's pick set up before.
            const sim::Weapon weapon = sim::weapon_kind(word(command, 2));
            if (hands.panel_stage == PanelStage::CLICKED && hands.panel_weapon == weapon) {
                hands.panel_stage = PanelStage::NONE;

                // Unless the panel never opened (its team could not choose
                // then): the choice is the keys' now.
                if (input.panel().open()) {
                    break;
                }
            }

            const Chooser how = chooser(state, input, devices, weapon);
            if (how.choice == Choice::KEY) {
                press(devices, hands, how.key);
            } else if (how.choice == Choice::CLICK) {
                static_cast<void>(devices.apply(PointerButtonEvent{.button = MouseButton::LEFT, .down = true}));
                hands.clicked = true;
            } else {
                made = Made::PANEL;
            }

            break;
        }
        default:
            break;
        }
    }

    // A key tapped this step (an arrow for 19) stays down until the next.
    for (std::size_t index = 0; index < held.size(); ++index) {
        if (held[index] != devices.down(HELD_KEYS[index]) && !std::ranges::contains(hands.tapped, HELD_KEYS[index])) {
            key(devices, HELD_KEYS[index], held[index]);
        }
    }

    return made;
}

struct Tally {
    std::size_t steps = 0;
    std::size_t compared = 0;   // steps with input commands from keys, or made
    std::size_t matched = 0;
    std::size_t panel = 0;
    std::size_t computer = 0;
    std::size_t unported = 0;   // steps where wh-controls reached a part not ported
    std::size_t commands = 0;   // input commands in steps that matched
    std::vector<std::string> first;
    std::vector<std::string_view> notes;
};

// What to play and what to print.
struct Options {
    std::size_t max_steps = SIZE_MAX;
    std::size_t show = 3;  // mismatches and unported parts per replay
    // Steps whose state, devices and next commands are printed.
    std::size_t trace_from = SIZE_MAX;
    std::size_t trace_to = 0;
};

std::string play(const fs::path& path, const wh::filesystem::GameFolder& folder, const Options& options, Tally& total) {
    const auto bytes = file_bytes(path);
    const auto file = wagame::parse(bytes);
    if (!file) {
        return "the file does not parse";
    }

    const auto header = wagame::parse_header(file->header, file->container_format);
    if (!header) {
        return "the header does not parse";
    }

    const auto builtins = wh::match_setup::game_builtin_schemes(folder);
    if (!builtins) {
        return std::format("the game's built-in schemes don't read (error {}, program error {}, built-in {})",
                           std::to_underlying(builtins.error().error), std::to_underlying(builtins.error().program),
                           builtins.error().index);
    }

    auto request = wh::match_setup::request_from_header(*header, {}, *builtins, file->wormhead_rules);
    if (!request) {
        return std::format("setup stops: {}", request.error().detail);
    }

    const auto map = wh::match_setup::map_request(file->map_descriptor);
    if (!map) {
        return std::format("setup stops: {}", map.error().detail);
    }

    request->map = *map;
    const auto source = wh::match_setup::land_source(file->map_descriptor);
    if (!source) {
        return std::format("setup stops: {}", source.error().detail);
    }

    auto set_up = wh::match_setup::set_up_match(*request, *source, folder, wh::match_setup::GfxArchive::GFX);
    if (!set_up) {
        return std::format("setup stops: {}", set_up.error().detail);
    }

    const auto summary = wagame::summarize(file->header, file->container_format);
    const auto recorded = wagame::decode_body(file->body, wagame::replay_stream(file->container_format, *summary));
    if (!recorded) {
        return "the body does not decode";
    }

    // The stream's frames, each up to and including its frame command (the
    // last may end without one), and where each starts: the players' next
    // commands, a few frames ahead of where the stream is read to.
    std::vector<std::vector<sim::Command>> frames(1);
    std::vector<std::size_t> frame_starts{0};

    for (std::size_t at = 0; at < recorded->size(); ++at) {
        const auto& entry = (*recorded)[at];
        frames.back().push_back(wh::match_engine::step_command(entry.command));

        if (entry.command.id == wh::protocol::commands::Id::FRAME_END && at + 1 < recorded->size()) {
            frames.emplace_back();
            frame_starts.push_back(at + 1);
        }
    }

    const auto frame_at = [&](std::size_t read) {
        if (read >= recorded->size()) {
            return frames.size();
        }

        return static_cast<std::size_t>(std::ranges::upper_bound(frame_starts, read) - frame_starts.begin()) - 1;
    };
    const std::vector<sim::Command> none;
    const auto frame = [&](std::size_t index) -> const std::vector<sim::Command>& {
        return index < frames.size() ? frames[index] : none;
    };

    MatchInput input(ActionReader(EdgeModel::WA, wa_bindings()));
    Devices devices;
    devices.set_window({.shortcuts = false});
    Hands hands;
    Tally tally;
    std::string stopped = "finished";
    std::vector<sim::Command> produced;
    std::optional<Made> made;
    // A played peer's report ended the last step early: the engine's next
    // step plays the rest of it, which the tool counts with it.
    bool cut_short = false;

    // Before a step: what wh-controls made for it, against the replay's input
    // commands for the team whose turn it is.
    const auto compare = [&](const sim::MatchState& state, std::span<const sim::Command> commands) {
        if (cut_short || !made) {
            return;
        }

        const sim::Team* team = turn_team(state);
        std::vector<sim::Command> expected;
        if (team != nullptr) {
            std::ranges::copy_if(commands, std::back_inserter(expected), [&](const sim::Command& command) {
                return input_command(command.id) && !command.payload.empty() && command.payload[0] == team->block.team;
            });
        }

        if (*made == Made::PANEL) {
            ++tally.panel;
        } else if (*made == Made::UNPORTED) {
            ++tally.unported;

            if (tally.notes.size() < options.show && !input.unported().empty()) {
                tally.notes.emplace_back(input.unported().front());
            }
        } else if (*made == Made::COMPUTER) {
            ++tally.computer;
        } else if (*made == Made::KEYS || !produced.empty()) {
            ++tally.compared;

            if (produced == expected) {
                ++tally.matched;
                tally.commands += expected.size();
            } else if (tally.first.size() < options.show) {
                const sim::Worm* worm = team != nullptr ? turn_worm(state, *team) : nullptr;
                const TeamInput& kept = input.team(team != nullptr ? team->block.team : 1);
                tally.first.push_back(std::format(
                    "    step {} (team {}, worm state {}; cursor {} {}{}, places {}{}{}{}, pointer {:x}): replay "
                    "{}, "
                    "wh-controls {}",
                    tally.steps, team != nullptr ? team->block.team : 0, worm != nullptr ? worm->entity.block.state : 0,
                    input.cursor().x >> 16, input.cursor().y >> 16, kept.aims_with_cursor ? " aiming" : "",
                    kept.keyboard.held() ? "k" : "-", kept.turn.held() ? "t" : "-", kept.pointer.held() ? "p" : "-",
                    std::format("{}{}{}{}", input.focus().keyboard.on_top(kept.keyboard) ? " k-top" : "",
                                input.focus().turn.on_top(kept.turn) ? " t-top" : "",
                                input.focus().pointer.on_top(kept.pointer) ? " p-top" : "",
                                kept.place_when_ready ? " ready" : ""),
                    input.pointer().read(devices).buttons.bits(), describe(expected), describe(produced)));
            }
        }
    };

    // The replay played as wh-sim-replay plays it: by the engine, from the
    // stream (wh::match_engine::ReplaySteps), up to its end.
    wh::match_engine::EngineOptions hooks{
        .observer = &input,
        .before_step = [&compare](const sim::MatchState& state,
                                  const wh::match_engine::StepAhead& ahead) { compare(state, ahead.commands); },
        .after_step =
            [&cut_short](const sim::MatchState& /*state*/, const wh::match_engine::TakenStep& taken) {
                cut_short = taken.taken != taken.commands.size();
            },
    };
    wh::match_engine::Engine engine(
        std::move(set_up->built->state), set_up->start_checksum, std::move(hooks),
        wh::match_engine::ReplaySteps(*recorded, wagame::engine_runs_frames(file->container_format, *summary),
                                      wh::match_engine::StreamEnd::STOP));

    while (tally.steps < options.max_steps) {
        const wh::match_engine::EngineFrame played = engine.frame();
        if (played.steps == 0) {
            break;
        }

        if (cut_short) {
            continue;
        }

        ++tally.steps;
        sim::MatchState& state = engine.match();
        if (!state.unported.parts.empty()) {
            stopped = std::format("wh-sim unported in step {}: {}", tally.steps - 1, state.unported.parts.front());
            break;
        }

        if (played.outcome == wh::match_engine::FrameOutcome::ENDED) {
            break;
        }

        // The keys for the next step's commands: those of the frame the
        // stream is read to.
        const std::size_t ahead = frame_at(std::get<wh::match_engine::ReplaySteps>(engine.source()).read_to());
        const sim::Team* next_team = turn_team(state);
        std::vector<sim::Command> next;
        if (next_team != nullptr) {
            std::ranges::copy_if(frame(ahead), std::back_inserter(next), [&](const sim::Command& command) {
                return input_command(command.id) && !command.payload.empty() &&
                       command.payload[0] == next_team->block.team;
            });
        }

        if (next_team != nullptr) {
            input.set_player(next_team->block.player);
        }

        input.settle(state, devices);
        // A weapon two steps on that only the panel chooses: the panel is
        // opened now. Not past another choice of the team's, which would shut
        // the panel and change what the keys choose.
        const auto chooses = [&](std::size_t step) {
            return std::ranges::any_of(frame(step), [&](const sim::Command& command) {
                return command.id == MessageId::SELECT_WEAPON && !command.payload.empty() &&
                       command.payload[0] == next_team->block.team;
            });
        };

        if (hands.panel_stage == PanelStage::NONE && next_team != nullptr && next_team->block.player >= 0 &&
            ahead + 2 < frames.size() && !chooses(ahead) && !chooses(ahead + 1)) {
            for (const sim::Command& command : frames[ahead + 2]) {
                if (command.id == MessageId::SELECT_WEAPON && command.payload.size() > 2 &&
                    command.payload[0] == next_team->block.team &&
                    chooser(state, input, devices, sim::weapon_kind(command.payload[2])).choice == Choice::PANEL) {
                    hands.panel_weapon = sim::weapon_kind(command.payload[2]);
                    hands.panel_stage = PanelStage::OPENING;
                    break;
                }
            }
        }

        made = next_team != nullptr ? make_up(state, *next_team, input, devices, hands, next) : Made::NONE;

        if (*made == Made::KEYS && next.empty()) {
            made = Made::NONE;
        }

        if (options.trace_from <= tally.steps && tally.steps <= options.trace_to && next_team != nullptr) {
            const sim::WormRecord* const record = worm_record(state, *next_team);
            std::println(
                "  trace {}: team {} weapon {} turn_running {} left {} armed {:x} aiming {} cursor {:x} {:x} sent {:x} "
                "{:x} next {}",
                tally.steps, next_team->block.team, std::to_underlying(next_team->block.weapon),
                record != nullptr ? record->turn_running : 0U, devices.down(MouseButton::LEFT),
                input.pointer().armed().bits(), input.team(next_team->block.team).aims_with_cursor, input.cursor().x,
                input.cursor().y, input.cursor().sent_x, input.cursor().sent_y, describe(next));
            std::println("      traits: direction {} point {} left-down {} right-down {} slot-left {} latch-left {}",
                         next_team->transient.weapon_traits.aims_with_direction,
                         next_team->transient.weapon_traits.aims_at_point, devices.down(Key::LEFT),
                         devices.down(Key::RIGHT), devices.slot_down(Key::LEFT),
                         static_cast<int>(devices.latch(Key::LEFT)));
            const WeaponPanel& panel = input.panel();
            std::println(
                "      panel: open {} team {} may {} rows {} cursor {} {} hovered {} stage {} weapon {} on-top {} "
                "alliance {} ({} of {})",
                panel.open(), panel.team(), panel.may_choose(), panel.grid().row_count, panel.cursor_x() >> 16,
                panel.cursor_y() >> 16, std::to_underlying(panel.hovered_weapon()),
                std::to_underlying(hands.panel_stage), std::to_underlying(hands.panel_weapon),
                input.focus().pointer.on_top(panel.place()), panel.alliance(), panel.alliance_index(),
                panel.active_count());
        }

        // A displayed frame between the steps.
        input.frame(state, devices, {});

        if (hands.wiggle != 0) {
            static_cast<void>(devices.apply(PointerMotion{.dx = -hands.wiggle, .dy = 0}));
            hands.wiggle = 0;
        }

        produced = input.produce(state, devices);

        if (!input.unported().empty() && *made != Made::PANEL) {
            made = Made::UNPORTED;
        }
    }

    total.steps += tally.steps;
    total.compared += tally.compared;
    total.matched += tally.matched;
    total.panel += tally.panel;
    total.computer += tally.computer;
    total.unported += tally.unported;
    total.commands += tally.commands;
    std::string line =
        std::format("{} steps; {} of {} steps with input matched ({} commands); {} panel, {} computer, {} unported; {}",
                    tally.steps, tally.matched, tally.compared, tally.commands, tally.panel, tally.computer,
                    tally.unported, stopped);

    for (const std::string_view note : tally.notes) {
        line += std::format("\n    unported: {}", note);
    }

    for (const std::string& mismatch : tally.first) {
        line += "\n" + mismatch;
    }

    return line;
}

// A count given on the command line: digits only, within size_t.
std::optional<std::size_t> count_of(std::string_view text) {
    std::size_t value = 0;
    const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), value);
    if (error != std::errc{} || end != text.data() + text.size() || text.empty()) {
        return std::nullopt;
    }

    return value;
}

}  // namespace

int main(int argc, char** argv) {
    const char* const game_dir_variable = std::getenv("WA_GAME_DIR");
    fs::path game_dir = game_dir_variable != nullptr ? game_dir_variable : ".";
    Options options;
    std::vector<fs::path> replays;
    const std::span<char*> arguments(argv, static_cast<std::size_t>(argc));
    for (std::size_t index = 1; index < arguments.size(); ++index) {
        const std::string_view argument = arguments[index];
        if (argument == "--game-dir" && index + 1 < arguments.size()) {
            game_dir = arguments[++index];
        } else if (argument == "--max-steps" && index + 1 < arguments.size()) {
            const auto value = count_of(arguments[++index]);
            if (!value) {
                replays.clear();
                break;
            }

            options.max_steps = *value;
        } else if (argument == "--trace" && index + 2 < arguments.size()) {
            const auto from = count_of(arguments[index + 1]);
            const auto to = count_of(arguments[index + 2]);
            if (!from || !to) {
                replays.clear();
                break;
            }

            options.trace_from = *from;
            options.trace_to = *to;
            index += 2;
        } else if (argument == "--show" && index + 1 < arguments.size()) {
            const auto value = count_of(arguments[++index]);
            if (!value) {
                replays.clear();
                break;
            }

            options.show = *value;
        } else if (argument.starts_with("--")) {
            // An option the usage does not name, or one without its value.
            replays.clear();
            break;
        } else if (fs::is_directory(argument)) {
            for (const auto& entry : fs::directory_iterator(argument)) {
                if (entry.path().extension() == ".WAgame") {
                    replays.push_back(entry.path());
                }
            }
        } else {
            replays.emplace_back(argument);
        }
    }

    if (replays.empty()) {
        std::println(std::cerr,
                     "usage: wh-input-replay [--game-dir DIR] [--max-steps N] [--show N] [--trace FROM TO] "
                     "FILE.WAgame|DIRECTORY...");
        return 2;
    }

    std::ranges::sort(replays);
    const wh::filesystem::GameFolder folder(game_dir);
    Tally total;

    for (const fs::path& path : replays) {
        std::println("{}: {}", path.filename().string(), play(path, folder, options, total));
    }

    std::println("{} replays: {} of {} steps with input matched ({} commands); {} panel, {} computer, {} unported",
                 replays.size(), total.matched, total.compared, total.commands, total.panel, total.computer,
                 total.unported);
    return 0;
}

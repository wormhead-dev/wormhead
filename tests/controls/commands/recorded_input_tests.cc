// SPDX-License-Identifier: GPL-3.0-or-later
// The parity matches' keys through wh-controls against the commands WA.exe made
// of them, and against the key requests WA.exe took inside the steps. Each
// parity case presses keys on given engine frames (the key scripts in
// tests/support/fixtures), applied right before the engine's message PRODUCE_INPUT, and
// the recorded match (the recordings dataset, WH_RECORDINGS_DIR) holds every
// step's commands as WA.exe queued them. The match plays through wh-sim from
// its first step; after each step the frame's transitions go to a Devices,
// wh-controls's MatchInput produces, and the next step's input commands must be
// exactly those, in order, with the same payloads. A displayed frame follows
// each step here, so a line timed by displayed frames ("frame+frames") lands
// that many steps after the first that reached its engine frame.
#include <wh/controls/commands/match_input.hh>
#include <wh/controls/events/control_name.hh>
#include <wh/controls/events/input_event.hh>
#include <wh/controls/profile/wa_bindings.hh>
#include <wh/sim/recording/recording.hh>
#include <wh/sim/state/settings_block.hh>

#include <support/dataset_files.hh>
#include <support/datasets.hh>

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <charconv>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <format>
#include <fstream>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <variant>
#include <vector>

using namespace wh::controls;
namespace sim = wh::sim;
namespace recording = wh::sim::recording;

namespace {

struct Transition {
    std::uint32_t frame = 0;
    // Timed by displayed frames: this many after the first displayed frame
    // that began with the engine's frame at least `frame`.
    std::optional<std::uint32_t> displayed;
    InputEvent event;
};

// A script's mouse button, by name.
std::optional<MouseButton> mouse_button(std::string_view name) {
    if (name == "MouseLeft") {
        return MouseButton::LEFT;
    }

    if (name == "MouseRight") {
        return MouseButton::RIGHT;
    }

    if (name == "MouseMiddle") {
        return MouseButton::MIDDLE;
    }

    return std::nullopt;
}

// A pointer motion's field: "dx dy".
PointerMotion read_motion(std::string_view text) {
    const auto space = text.find(' ');
    REQUIRE(space != std::string_view::npos);
    PointerMotion motion;
    const char* const begin = std::to_address(text.begin());
    const auto x = std::from_chars(begin, begin + space, motion.dx);
    const auto y = std::from_chars(begin + space + 1, std::to_address(text.end()), motion.dy);
    REQUIRE(x.ec == std::errc{});
    REQUIRE(y.ec == std::errc{});
    return motion;
}

// A typed character's field: the character itself, or 0xNN.
char32_t read_character(std::string_view text) {
    if (text.size() == 1) {
        return static_cast<unsigned char>(text.front());
    }

    REQUIRE(text.size() == 4);
    REQUIRE(text.starts_with("0x"));
    std::uint32_t code = 0;
    std::from_chars(std::to_address(text.begin()) + 2, std::to_address(text.end()), code, 16);
    REQUIRE(code != 0);
    return static_cast<char32_t>(code);
}

// A parity case's script: "frame,key,down" lines, '#' comments. The frame
// is an engine frame, or "frame+frames" in displayed frames; "char" types
// the character in the third field, "pointer" moves the pointer by it, and
// the mouse's buttons are always timed by displayed frames. The engine
// menu's choices ("frame,menu,...") are the engine's, not the input's.
std::vector<Transition> read_script(const std::filesystem::path& path) {
    std::ifstream file(path);
    std::vector<Transition> transitions;
    std::string line;
    while (std::getline(file, line)) {
        if (!line.empty() && line.back() == '\r') {
            line.pop_back();
        }

        if (line.empty() || line.front() == '#') {
            continue;
        }

        const std::string_view text = line;
        const auto first = text.find(',');
        const auto second = text.find(',', first + 1);
        REQUIRE(second != std::string_view::npos);
        Transition transition;
        const auto plus = text.substr(0, first).find('+');
        const char* const begin = std::to_address(text.begin());
        std::from_chars(begin, begin + std::min(plus, first), transition.frame);

        if (plus != std::string_view::npos) {
            std::uint32_t frames = 0;
            std::from_chars(begin + plus + 1, begin + first, frames);
            transition.displayed = frames;
        }

        std::string name(text.substr(first + 1, second - first - 1));
        const std::string_view field = text.substr(second + 1);
        if (name == "menu") {
            continue;
        }

        if (name == "char") {
            transition.event = TextEvent{.code_point = read_character(field)};
            transition.displayed = transition.displayed.value_or(0);
        } else if (name == "pointer") {
            transition.event = read_motion(field);
            transition.displayed = transition.displayed.value_or(0);
        } else if (const auto button = mouse_button(name)) {
            transition.event = PointerButtonEvent{.button = *button, .down = field == "1"};
            transition.displayed = transition.displayed.value_or(0);
        } else {
            // SDL names the digit keys by their digit.
            if (name.size() == 1 && name.front() >= '0' && name.front() <= '9') {
                name.insert(0, "Digit");
            }

            const auto control = control_named(name);
            INFO(name);
            REQUIRE(control.has_value());
            transition.event = KeyEvent{.key = control.value().key(), .down = field == "1"};
        }

        transitions.push_back(transition);
    }

    return transitions;
}

// The commands a team's input makes; the rest of a step's queue is the
// engine's.
bool input_command(const sim::Command& command) {
    switch (command.id) {
    case sim::MessageId::AIM_POSITION:
    case sim::MessageId::SET_TARGET_HANDLE:
    case sim::MessageId::SET_CURSOR_WAY:
    case sim::MessageId::ARM_POSITION_LOCK:
    case sim::MessageId::WALK_LEFT:
    case sim::MessageId::WALK_RIGHT:
    case sim::MessageId::AIM_UP:
    case sim::MessageId::AIM_DOWN:
    case sim::MessageId::JUMP:
    case sim::MessageId::BACKFLIP:
    case sim::MessageId::FIRE:
    case sim::MessageId::FIRE_RELEASED:
    case sim::MessageId::DETONATE:
    case sim::MessageId::STEER_LEFT:
    case sim::MessageId::STEER_RIGHT:
    case sim::MessageId::SET_FUSE:
    case sim::MessageId::SET_COUNT:
    case sim::MessageId::SET_BOUNCE:
    case sim::MessageId::SET_TARGET:
    case sim::MessageId::SELECT_WEAPON:
    case sim::MessageId::NEXT_WORM:
    case sim::MessageId::LOCK_FACING:
        return true;
    default:
        return false;
    }
}

std::string describe(const std::vector<sim::Command>& commands) {
    std::string text;

    for (const sim::Command& command : commands) {
        text += std::format("{}(", static_cast<int>(command.id));

        for (const std::int32_t word : command.payload) {
            text += std::format(" {}", word);
        }

        text += " ) ";
    }

    return text.empty() ? "none" : text;
}

// Hands the step's events to the input, and keeps the key requests the step
// took.
class Taking final : public sim::MatchObserver {
public:
    explicit Taking(MatchInput& input) : input_(input) {}

    void on_event(const sim::MatchEvent& event) noexcept override {
        if (const auto* request = std::get_if<sim::LocalRequestTaken>(&event)) {
            const sim::LocalRequest kind = request->request;
            taken.team_replay_key = taken.team_replay_key || kind == sim::LocalRequest::TEAM_REPLAY_KEY;
            taken.manager_replay_key = taken.manager_replay_key || kind == sim::LocalRequest::MANAGER_REPLAY_KEY;
            taken.skip_key = taken.skip_key || kind == sim::LocalRequest::SKIP_KEY;
        }

        input_.on_event(event);
    }

    sim::LocalInput taken;

private:
    MatchInput& input_;
};

std::string describe(const sim::LocalInput& input) {
    return std::format("R by the team {}, R by the manager {}, Space {}", input.team_replay_key,
                       input.manager_replay_key, input.skip_key);
}

struct Outcome {
    std::size_t steps = 0;
    std::size_t commands = 0;
    std::size_t requests = 0;  // key requests the step took, as WA.exe's
    std::optional<std::string> failure;
};

Outcome play(std::string_view name, const std::filesystem::path& script) {
    const auto match =
        recording::decode(sim::testing::file_bytes(wh::testing::recordings() / std::format("{}.wasim", name)));
    REQUIRE(match.has_value());
    auto start = recording::starting_state(match.value());
    REQUIRE(start.has_value());
    sim::MatchState state = std::move(start).value();
    const std::vector<Transition> transitions =
        script.empty() ? std::vector<Transition>{} : read_script(std::filesystem::path(WH_FIXTURES_DIR) / script);
    std::vector<Transition> keyed;  // by engine frames
    std::vector<Transition> shown;  // by displayed frames
    for (const Transition& transition : transitions) {
        (transition.displayed ? shown : keyed).push_back(transition);
    }

    // Whether WA.exe recorded the match: then the chat line is the console.
    constexpr std::size_t RECORDS_OFFSET = offsetof(sim::SettingsBlock, records_game);
    const std::vector<std::uint8_t>& scheme = match.value().scheme;
    const EngineFrame engine{.records = scheme.size() > RECORDS_OFFSET && scheme[RECORDS_OFFSET] != 0};

    Devices devices;
    // The scripts write WA.exe's key tables directly, past its window
    // procedure's own keys.
    devices.set_window({.shortcuts = false});
    MatchInput input(ActionReader(EdgeModel::WA, wa_bindings()));
    std::vector<sim::Command> produced;
    std::size_t next = 0;
    std::size_t next_shown = 0;
    std::uint32_t displayed = 0;  // displayed frames begun
    // (engine frame, the first displayed frame that began with it)
    std::vector<std::pair<std::uint32_t, std::uint32_t>> first_shown;
    Outcome outcome;

    for (std::size_t index = 0; index < match.value().steps.size(); ++index) {
        const recording::Step& expected = match.value().steps[index];
        if (expected.before) {
            auto taken = recording::state_of(match.value(), *expected.before);
            REQUIRE(taken.has_value());
            state = std::move(taken).value();
        }

        std::vector<sim::Command> queued;
        std::ranges::copy_if(expected.commands, std::back_inserter(queued), input_command);

        if (queued != produced) {
            outcome.failure = std::format("step {} (frame {}): WA.exe queued {}, wh-controls produced {}", index + 1,
                                          state.data.frame.frame, describe(queued), describe(produced));
            return outcome;
        }

        outcome.commands += queued.size();
        // The step's key requests answered by wh-controls; the engine's queue, its
        // own frame held or not and the display's ticks are the recording's.
        sim::LocalInput asked = input.local_input(state, devices);
        asked.queue_drained = expected.input.queue_drained;
        asked.display_ticks = expected.input.display_ticks;
        asked.engine_frame_held = expected.input.engine_frame_held;
        Taking taking(input);
        sim::before_recorded_step(state);
        sim::step(state, expected.commands, asked, &taking);
        taking.taken.queue_drained = expected.input.queue_drained;
        taking.taken.display_ticks = expected.input.display_ticks;
        taking.taken.engine_frame_held = expected.input.engine_frame_held;

        if (taking.taken != expected.input) {
            outcome.failure =
                std::format("step {} (frame {}): WA.exe took {}, wh-sim with wh-controls's answers {}", index + 1,
                            state.data.frame.frame, describe(expected.input), describe(taking.taken));
            return outcome;
        }

        outcome.requests += static_cast<std::size_t>(taking.taken.team_replay_key) +
                            static_cast<std::size_t>(taking.taken.manager_replay_key) +
                            static_cast<std::size_t>(taking.taken.skip_key);
        input.settle(state, devices);

        while (next < keyed.size() && keyed[next].frame <= state.data.frame.frame) {
            static_cast<void>(devices.apply(keyed[next].event));
            ++next;
        }

        // A displayed frame between the steps, and the lines due by it.
        const std::uint32_t now = ++displayed;
        if (first_shown.empty() || first_shown.back().first != state.data.frame.frame) {
            first_shown.emplace_back(state.data.frame.frame, now);
        }

        while (next_shown < shown.size()) {
            const Transition& transition = shown[next_shown];
            const auto first = std::ranges::find_if(
                first_shown, [&transition](const auto& entry) { return entry.first >= transition.frame; });
            if (first == first_shown.end() || now < first->second + transition.displayed.value()) {
                break;
            }

            static_cast<void>(devices.apply(transition.event));
            ++next_shown;
        }

        input.frame(state, devices, engine);
        produced = input.produce(state, devices);

        if (!input.unported().empty()) {
            outcome.failure = std::format("step {}: {}", index + 1, input.unported().front());
            return outcome;
        }

        ++outcome.steps;
    }

    return outcome;
}

void check(std::string_view name, const std::filesystem::path& script) {
    const Outcome outcome = play(name, script);
    INFO(std::format("{}: {} steps, {} input commands and {} key requests matched", name, outcome.steps,
                     outcome.commands, outcome.requests));

    if (outcome.failure) {
        FAIL(*outcome.failure);
    }

    CHECK(outcome.steps > 0);
}

}  // namespace

TEST_CASE("the keys of human-jump make the commands WA.exe made", "[dataset]") {
    check("human-jump", "human/jump.csv");
}

TEST_CASE("the keys of human-backflip make the commands WA.exe made", "[dataset]") {
    check("human-backflip", "human/backflip.csv");
}

TEST_CASE("the keys of human-walk make the commands WA.exe made", "[dataset]") {
    check("human-walk", "human/walk.csv");
}

TEST_CASE("the keys of human-aim make the commands WA.exe made", "[dataset]") { check("human-aim", "human/aim.csv"); }

TEST_CASE("the keys of human-noop-keys make the commands WA.exe made", "[dataset]") {
    check("human-noop-keys", "human/negative.csv");
}

TEST_CASE("the keys of drowning make the commands WA.exe made", "[dataset]") {
    check("drowning", "no-weapons-death.csv");
}

TEST_CASE("the keys of drown-moving make the commands WA.exe made", "[dataset]") {
    check("drown-moving", "human/drown-moving.csv");
}

TEST_CASE("the keys of turn-change make the commands WA.exe made", "[dataset]") {
    check("turn-change", "no-weapons-input.csv");
}

TEST_CASE("the keys of fall-and-grave make the commands WA.exe made", "[dataset]") {
    check("fall-and-grave", "no-weapons-fall.csv");
}

TEST_CASE("the keys of combined-keys make the commands WA.exe made", "[dataset]") {
    check("combined-keys", "no-weapons-combined.csv");
}

TEST_CASE("the keys of slope make the commands WA.exe made", "[dataset]") { check("slope", "no-weapons-slope.csv"); }

TEST_CASE("the keys of high-jump make the commands WA.exe made", "[dataset]") {
    check("high-jump", "no-weapons-highjump.csv");
}

TEST_CASE("the keys of instant-replay make the commands WA.exe made", "[dataset]") {
    check("instant-replay", "no-weapons-replay.csv");
}

TEST_CASE("the keys of instant-replay-skip make the commands WA.exe made", "[dataset]") {
    check("instant-replay-skip", "no-weapons-replay-skip.csv");
}

TEST_CASE("the keys of instant-replay-no-damage make the commands WA.exe made", "[dataset]") {
    check("instant-replay-no-damage", "no-weapons-replay-nodamage.csv");
}

TEST_CASE("the keys of bazooka make the commands WA.exe made", "[dataset]") { check("bazooka", "bazooka.csv"); }

TEST_CASE("the keys of bazooka-hit make the commands WA.exe made", "[dataset]") {
    check("bazooka-hit", "bazooka-hit.csv");
}

TEST_CASE("the keys of bazooka-turned make the commands WA.exe made", "[dataset]") {
    check("bazooka-turned", "bazooka-turned.csv");
}

TEST_CASE("the pointer and buttons of bazooka-panel make the commands WA.exe made", "[dataset]") {
    check("bazooka-panel", "bazooka-panel.csv");
}

// WA.exe did not record the match, so the open line is no console, and with
// no network nothing reads it: what is typed goes nowhere, PageUp does not
// shut it, and its keyboard place keeps the team's keys off.
TEST_CASE("the chat line of chat-line holds the team's keys as WA.exe's did", "[dataset]") {
    check("chat-line", "chat-line.csv");
}

TEST_CASE("the keys of the menu cases make the commands WA.exe made", "[dataset]") {
    check("menu-draw", "menu-draw.csv");
    check("menu-quit", "menu-quit.csv");
    check("menu-sudden-death", "menu-sudden-death.csv");
}

TEST_CASE("matches without keys make no input commands", "[dataset]") {
    for (const std::string_view name : {"sudden-death", "seed-3", "seed-0x9e3779b9", "first-second-picture"}) {
        check(name, {});
    }
}

// SPDX-License-Identifier: GPL-3.0-or-later
// The parity matches through the live engine: WA.exe played each live from
// a key script (tests/support/fixtures/*.csv), pressed right before the
// engine's message PRODUCE_INPUT, and every step's commands and state were recorded
// inside it (the recordings dataset, WH_RECORDINGS_DIR). Here the same keys
// go through wh-controls's
// MatchInput into Engine, which must put together the same commands for
// every step (the checksums, the timing reports, the input, the frames, the
// instant replay's log), reach the same state after it, take the same sync
// points with the same checksums, and reload the turn's snapshot for the
// instant replay as WA.exe did.
//
// The timing report (command 12) reads the system's clock; its clock here is
// made to tell the times the recording's reports show. A recording from format
// 7 on carries the display's ticks before each step, which reach the match as
// message PRESENTATION with it; before, it carries what they did instead. Where an older
// recording shows WA.exe's state changed between two steps outside the engine
// (a worm's idle count started over by its message PRESENTATION), the match is taken over
// from the recording, its replay's log kept. From format 7 on nothing but the
// ticks, the instant replay's reload and the menu's choice may change it
// there: the live engine must do the rest itself, and a difference fails the
// case. A script's menu choice ("frame,menu,sudden_death|draw|quit") is made
// as it was made in WA.exe, once the engine's frame is reached and before the
// next step: what WA.exe's choice changed between the steps must then be what
// the live engine's did.
//
// A line "frame+frames,key,down", "frame[+frames],char,c|0xNN",
// "frame[+frames],pointer,dx dy" or "frame[+frames],MouseLeft,down" (or
// MouseRight, MouseMiddle) is timed by displayed frames, as WA.exe's run timed
// it: that many displayed frames after the first one that began with the
// engine's frame at least the given one, at the displayed frame's start. While
// the chat line holds the recorded match the engine's frame stands still, and
// each displayed frame here reads the keys and the typed text and dispatches
// the line's messages into the recording, without a step.
#include <wh/controls/commands/match_input.hh>
#include <wh/controls/engine/chat_line.hh>
#include <wh/controls/engine/local_action.hh>
#include <wh/controls/events/control_name.hh>
#include <wh/controls/events/pointer_button_event.hh>
#include <wh/controls/events/pointer_motion.hh>
#include <wh/controls/events/text_event.hh>
#include <wh/controls/profile/wa_bindings.hh>
#include <wh/match_engine/engine.hh>
#include <wh/match_engine/playback.hh>
#include <wh/match_engine/recording.hh>
#include <wh/protocol/wagame.hh>
#include <wh/sim/checksum/match_checksum.hh>
#include <wh/sim/messages/sync_command.hh>
#include <wh/sim/recording/recording.hh>
#include <wh/sim/state/settings_block.hh>
#include <wh/sim/state/transient_image.hh>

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
#include <map>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

using namespace wh::match_engine;
namespace controls = wh::controls;
namespace sim = wh::sim;
namespace recording = wh::sim::recording;
namespace protocol = wh::protocol;

namespace {

// The engine menu's confirmed choices.
enum class MenuChoice : std::uint8_t {
    SUDDEN_DEATH,
    DRAW,
    QUIT
};

struct Transition {
    std::uint32_t frame = 0;
    controls::Key key = controls::Key::NONE;
    bool down = false;
    std::optional<MenuChoice> menu;
    // Timed by displayed frames: this many after the first displayed frame
    // that began with the engine's frame at least `frame`.
    std::optional<std::uint32_t> displayed;
    std::optional<char32_t> character;  // typed (WM_CHAR)
    std::optional<controls::PointerMotion> motion;
    std::optional<controls::MouseButton> button;
};

// A script's mouse button, by name.
std::optional<controls::MouseButton> mouse_button(std::string_view name) {
    if (name == "MouseLeft") {
        return controls::MouseButton::LEFT;
    }

    if (name == "MouseRight") {
        return controls::MouseButton::RIGHT;
    }

    if (name == "MouseMiddle") {
        return controls::MouseButton::MIDDLE;
    }

    return std::nullopt;
}

// A pointer motion's field: "dx dy".
controls::PointerMotion read_motion(const std::string& text) {
    const auto space = text.find(' ');
    REQUIRE(space != std::string::npos);
    controls::PointerMotion motion;
    const auto x = std::from_chars(text.data(), text.data() + space, motion.dx);
    const auto y = std::from_chars(text.data() + space + 1, text.data() + text.size(), motion.dy);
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
    std::from_chars(text.data() + 2, text.data() + text.size(), code, 16);
    REQUIRE(code != 0);
    return static_cast<char32_t>(code);
}

// A parity case's key script: "frame,key,down" lines, '#' comments; a key
// "menu" makes the menu's choice named in the third field, and "char" types
// the character in it.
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

        const auto first = line.find(',');
        const auto second = line.find(',', first + 1);
        REQUIRE(second != std::string::npos);
        Transition transition;
        // "frame" or "frame+frames"
        const auto plus = std::string_view(line).substr(0, first).find('+');
        std::from_chars(line.data(), line.data() + std::min(plus, first), transition.frame);

        if (plus != std::string_view::npos) {
            std::uint32_t frames = 0;
            std::from_chars(line.data() + plus + 1, line.data() + first, frames);
            transition.displayed = frames;
        }

        std::string name = line.substr(first + 1, second - first - 1);
        if (name == "char") {
            transition.character = read_character(std::string_view(line).substr(second + 1));
            transition.displayed = transition.displayed.value_or(0);
            transitions.push_back(transition);
            continue;
        }

        // The pointer, always timed by displayed frames.
        if (name == "pointer") {
            transition.motion = read_motion(line.substr(second + 1));
            transition.displayed = transition.displayed.value_or(0);
            transitions.push_back(transition);
            continue;
        }

        if (const auto button = mouse_button(name)) {
            transition.button = button;
            transition.down = line.substr(second + 1) == "1";
            transition.displayed = transition.displayed.value_or(0);
            transitions.push_back(transition);
            continue;
        }

        if (name == "menu") {
            const std::string choice = line.substr(second + 1);
            INFO(choice);
            REQUIRE((choice == "sudden_death" || choice == "draw" || choice == "quit"));
            transition.menu = choice == "sudden_death" ? MenuChoice::SUDDEN_DEATH
                              : choice == "draw"       ? MenuChoice::DRAW
                                                       : MenuChoice::QUIT;
            transitions.push_back(transition);
            continue;
        }

        // SDL names the digit keys by their digit.
        if (name.size() == 1 && name.front() >= '0' && name.front() <= '9') {
            name.insert(0, "Digit");
        }

        const auto control = controls::control_named(name);
        INFO(name);
        REQUIRE(control.has_value());
        transition.key = control.value().key();
        transition.down = line.substr(second + 1) == "1";
        transitions.push_back(transition);
    }

    return transitions;
}

std::string describe(std::span<const sim::Command> commands) {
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

// Every character drawn on a wide line, and no clipboard: the parity
// cases type only what the chat font has.
class TypedText final : public controls::ChatHost {
public:
    [[nodiscard]] bool has_glyph(std::uint8_t /*character*/) const override { return true; }

    [[nodiscard]] std::int32_t width(std::string_view text) const override {
        return static_cast<std::int32_t>(text.size()) * 6;
    }

    [[nodiscard]] std::int32_t line_width() const override { return 400; }

    [[nodiscard]] std::u32string clipboard() const override { return {}; }
};

// The keys and pointer of the script, through wh-controls.
class ScriptInput final : public LiveInput {
public:
    ScriptInput(controls::MatchInput& match_input, controls::Devices& devices)
        : input_(match_input)
        , devices_(devices) {}

    std::vector<sim::Command> produce(const sim::MatchState& match) override { return input_.produce(match, devices_); }

    sim::LocalInput keys(const sim::MatchState& match) override { return input_.local_input(match, devices_); }

    std::vector<sim::PlacementProbe> probes() override { return input_.take_probes(); }

private:
    controls::MatchInput& input_;
    controls::Devices& devices_;
};

constexpr std::uint32_t REPORT_BASE = 0x02020202;
constexpr std::int32_t REPORT_TICKS = 32;

// The clock the timing reports read, told before each step what the
// recording's report says: it stands still between reports, and moves on by
// what makes the report's lateness the recorded one, from what the engine
// carries over.
class RecordedClock {
public:
    void expect(std::span<const sim::Command> commands, std::int32_t carry) {
        report_.reset();
        carry_ = carry;

        for (const sim::Command& command : commands) {
            if (command.id == sim::TimingReport::ID && command.payload.size() == 2) {
                report_ = static_cast<std::uint32_t>(command.payload[0]) - REPORT_BASE;
            }
        }
    }

    std::uint64_t read() {
        if (report_) {
            now_ += static_cast<std::uint64_t>(REPORT_TICKS - carry_) + *report_;
            report_.reset();
        }

        return now_;
    }

private:
    std::optional<std::uint32_t> report_;
    std::uint64_t now_ = 1000;
    std::int32_t carry_ = 0;
};

// The first way the match went apart from WA.exe's after a step.
std::optional<std::string> difference(const sim::MatchState& state, const recording::Recording& match,
                                      const recording::Step& expected) {
    const sim::StateImage image = sim::write_state(state);
    if (recording::digest(image.hashed) != expected.hashed) {
        return "the hashed record";
    }

    if (recording::digest(image.unhashed) != expected.unhashed) {
        return "the unhashed record";
    }

    if (recording::landscape_digest(state.landscape) != expected.landscape) {
        return "the landscape";
    }

    if (recording::transient_digest(sim::transient_of(state), match.digest_names) != expected.transient) {
        return "the state outside the stream";
    }

    return std::nullopt;
}

// How the reloaded match differs from the state WA.exe's reload left.
std::optional<std::string> reload_difference(const sim::MatchState& ours, const sim::MatchState& theirs,
                                             const recording::Recording& match) {
    const sim::StateImage our_image = sim::write_state(ours);
    const sim::StateImage their_image = sim::write_state(theirs);
    if (our_image.hashed != their_image.hashed) {
        return "the hashed record";
    }

    if (our_image.unhashed != their_image.unhashed) {
        return "the unhashed record";
    }

    if (!(ours.landscape == theirs.landscape)) {
        return "the landscape";
    }

    std::map<std::string, std::int64_t, std::less<>> their_values;

    for (const auto& [name, value] : sim::describe(sim::transient_of(theirs))) {
        their_values.emplace(name, value);
    }

    std::string names;

    for (const auto& [name, value] : sim::describe(sim::transient_of(ours))) {
        const bool judged = std::ranges::contains(match.digest_names, name);

        if (const auto found = their_values.find(name);
            judged && found != their_values.end() && found->second != value) {
            names += std::format(" {} (ours {}, WA.exe's {})", name, value, found->second);
        }
    }

    const sim::TransientImage our_transient = sim::transient_of(ours);
    const sim::TransientImage their_transient = sim::transient_of(theirs);
    if (our_transient.cache_entity != their_transient.cache_entity) {
        names += std::format(" the cache entity (ours {}, WA.exe's {})", our_transient.cache_entity,
                             their_transient.cache_entity);
    }

    if (our_transient.overlaps != their_transient.overlaps) {
        names += " the broad-phase flags";
    }

    if (!names.empty()) {
        return "outside the stream:" + names;
    }

    return std::nullopt;
}

struct Outcome {
    std::size_t steps = 0;
    std::size_t syncs = 0;
    std::size_t reloads = 0;
    std::size_t takeovers = 0;
    std::size_t played_back = 0;  // sync points the recording passed when played back
    std::size_t stop_frames = 0;  // frames from a menu's ending choice to the stop
    std::size_t chat_lines = 0;   // the chat line's messages sent
    std::size_t held_frames = 0;  // displayed frames the chat line held the match
    std::size_t fast_ticks = 0;   // display ticks the engine took itself in a fast replay
    bool records = false;         // WA.exe recorded the match
    std::optional<std::size_t> syncs_before_takeover;
    std::optional<std::string> failure;
};

// Enough frames for the round's end to fade out (52).
constexpr std::size_t STOP_FRAME_LIMIT = 200;

// `told_of_ticks`: the engine tells the test of the display ticks it takes
// itself (EngineOptions::display_tick).
Outcome play(std::string_view name, const std::filesystem::path& script, bool told_of_ticks) {
    const auto decoded =
        recording::decode(sim::testing::file_bytes(wh::testing::recordings() / std::format("{}.wasim", name)));
    REQUIRE(decoded.has_value());
    const recording::Recording& match = decoded.value();
    auto start = recording::starting_state(match);
    REQUIRE(start.has_value());
    REQUIRE(match.start_checksum.has_value());
    std::vector<Transition> transitions =
        script.empty() ? std::vector<Transition>{} : read_script(std::filesystem::path(WH_FIXTURES_DIR) / script);
    // The lines timed by displayed frames, apart.
    std::vector<Transition> shown;
    std::ranges::copy_if(transitions, std::back_inserter(shown),
                         [](const Transition& transition) { return transition.displayed.has_value(); });
    std::erase_if(transitions, [](const Transition& transition) { return transition.displayed.has_value(); });

    controls::Devices devices;
    devices.set_window({.shortcuts = false});
    controls::MatchInput match_input(controls::ActionReader(controls::EdgeModel::WA, controls::wa_bindings()));
    const TypedText typed_text;
    match_input.set_chat_host(&typed_text);
    ScriptInput script_input(match_input, devices);
    RecordedClock clock;
    Outcome outcome;
    std::size_t index = 0;  // the recording's next step

    // Whether WA.exe recorded the match: only then is the
    // chat line the console, which holds the match while open. The scripted
    // matches record none, so their chat line holds nothing.
    constexpr std::size_t RECORDS_OFFSET = offsetof(sim::SettingsBlock, records_game);
    outcome.records = match.scheme.size() > RECORDS_OFFSET && match.scheme[RECORDS_OFFSET] != 0;
    const bool records = outcome.records;

    const auto fail = [&](std::string text) {
        if (!outcome.failure) {
            outcome.failure = std::move(text);
        }
    };
    // Format 7 on: the display's ticks of each step.
    const bool carries_ticks =
        std::ranges::any_of(match.steps, [](const recording::Step& step) { return step.input.display_ticks != 0; });
    EngineOptions options;
    options.clock = [&clock] { return clock.read(); };
    options.observer = &match_input;
    options.tick_messages = carries_ticks;
    options.records = true;

    if (told_of_ticks) {
        options.display_tick = [&](const sim::MatchState& /*state*/) { ++outcome.fast_ticks; };
    }

    options.after_reload = [&](const sim::MatchState& state) {
        ++outcome.reloads;

        if (index >= match.steps.size() || !match.steps[index].before) {
            fail(std::format("step {}: a reload WA.exe did not make", index + 1));
            return;
        }

        const auto theirs = recording::state_of(match, *match.steps[index].before);
        REQUIRE(theirs.has_value());

        if (const auto differs = reload_difference(state, *theirs, match)) {
            fail(std::format("step {}: the reload differs from WA.exe's in {}", index + 1, *differs));
        }
    };
    options.after_step = [&](const sim::MatchState& state, const TakenStep& taken) {
        if (index >= match.steps.size()) {
            fail("a step past the recording's end");
            return;
        }

        const recording::Step& expected = match.steps[index];
        const std::size_t number = ++index;
        if (!std::ranges::equal(taken.commands, expected.commands)) {
            fail(std::format("step {} (frame {}): WA.exe took {}, the live engine {}", number,
                             state.data.frame.frame - 1, describe(expected.commands), describe(taken.commands)));
        }

        if (taken.input.queue_drained != expected.input.queue_drained) {
            fail(std::format("step {}: the queue drained {} in WA.exe, {} here", number, expected.input.queue_drained,
                             taken.input.queue_drained));
        }

        if (const auto differs = difference(state, match, expected)) {
            fail(std::format("step {} of {}: {} differs from WA.exe's", number, match.steps.size(), *differs));
        }

        const bool took = sim::took_sync_point(state);
        if (took != expected.sync.has_value()) {
            fail(std::format("step {}: a sync point in WA.exe {}, here {}", number, expected.sync.has_value(), took));
        } else if (took) {
            ++outcome.syncs;

            if (expected.sync->hash != sim::match_checksum(state) || expected.sync->frame != state.data.frame.frame) {
                fail(std::format("step {}: the sync point's checksum differs", number));
            }
        }

        if (!state.unported.parts.empty()) {
            fail(std::format("step {}: wh-sim ran {}", number, state.unported.parts.front()));
        }
    };

    Engine live(std::move(start).value(), match.start_checksum.value(), options);
    std::size_t next = 0;
    bool chose = false;  // a menu choice made since the last step
    std::size_t next_shown = 0;
    std::uint32_t displayed = 0;  // displayed frames begun
    // (engine frame, the first displayed frame that began with it)
    std::vector<std::pair<std::uint32_t, std::uint32_t>> first_shown;
    bool holds = false;  // the chat line holds the match
    // A displayed frame begins: the lines due by displayed frames.
    const auto begin_displayed_frame = [&] {
        const std::uint32_t now = ++displayed;
        const std::uint32_t frame = live.match().data.frame.frame;
        if (first_shown.empty() || first_shown.back().first != frame) {
            first_shown.emplace_back(frame, now);
        }
        while (next_shown < shown.size()) {
            const Transition& transition = shown[next_shown];
            const auto first = std::ranges::find_if(
                first_shown, [&transition](const auto& entry) { return entry.first >= transition.frame; });
            if (first == first_shown.end() || now < first->second + transition.displayed.value()) {
                break;
            }

            ++next_shown;

            if (transition.character) {
                static_cast<void>(devices.apply(controls::TextEvent{.code_point = transition.character.value()}));
            } else if (transition.motion) {
                static_cast<void>(devices.apply(transition.motion.value()));
            } else if (transition.button) {
                static_cast<void>(devices.apply(
                    controls::PointerButtonEvent{.button = transition.button.value(), .down = transition.down}));
            } else {
                static_cast<void>(devices.apply(controls::KeyEvent{.key = transition.key, .down = transition.down}));
            }
        }
    };
    // The displayed frame's keys, then the chat line's messages into the
    // recording, and whether the line now holds the match.
    const auto read_input = [&] {
        match_input.frame(live.match(), devices, {.records = records, .replay_again = live.reload_due()});

        for (const controls::LocalAction& action : match_input.take_local_actions()) {
            if (std::holds_alternative<controls::ReplayAgain>(action)) {
                live.replay_again();
            }
        }

        const std::vector<sim::Command> lines = match_input.take_chat();
        outcome.chat_lines +=
            static_cast<std::size_t>(std::ranges::count(lines, sim::MessageId::CHAT, &sim::Command::id));

        // The live engine records its match for the playback check below;
        // its chat lines and their hold are WA.exe's only when it recorded.
        if (records) {
            live.chat(lines);
        }

        holds = records && match_input.chat().open && !match_input.away();
        live.hold_for_chat(holds);

        if (!match_input.unported().empty()) {
            fail(std::format("step {}: wh-controls ran {}", index, match_input.unported().front()));
        }
    };

    while (index < match.steps.size() && !outcome.failure) {
        const recording::Step& expected = match.steps[index];

        // What WA.exe's menu choice changed must be what the live engine's
        // did.
        if (chose && expected.before) {
            const auto theirs = recording::state_of(match, *expected.before);
            REQUIRE(theirs.has_value());

            if (const auto differs = reload_difference(live.match(), theirs.value(), match)) {
                fail(std::format("step {}: after the menu's choice {} differs from WA.exe's", index + 1, *differs));
            }
        }

        // WA.exe's state changed between the steps outside the engine: an
        // older recording's display ticks, which the match is taken over for,
        // keeping the replay's log; from format 7 on, something the live
        // engine missed.
        else if (expected.before && !live.reload_due()) {
            auto taken = recording::state_of(match, *expected.before);
            REQUIRE(taken.has_value());
            sim::MatchState& state = taken.value();

            if (carries_ticks) {
                fail(std::format("step {}: WA.exe changed {} between the steps, which the live engine did not",
                                 index + 1, reload_difference(live.match(), state, match).value_or("nothing judged")));
                break;
            }

            state.transient.replay_log.entries = live.match().transient.replay_log.entries;
            live.match() = std::move(state);

            if (outcome.takeovers++ == 0) {
                outcome.syncs_before_takeover = outcome.syncs;
            }
        }

        for (std::int32_t tick = 0; tick < expected.input.display_ticks; ++tick) {
            live.display_tick();
        }

        clock.expect(expected.commands, live.timing_carry());
        std::size_t guard = 0;
        std::size_t held = 0;

        while (live.frame(script_input) == 0) {
            // The chat line holds the match: a displayed frame of its own,
            // whose display ticks are the step's.
            if (holds) {
                ++held;
                begin_displayed_frame();
                read_input();
            } else {
                live.display_tick();
            }

            if (++guard > 1000) {
                fail(std::format("step {}: the engine takes no step", index + 1));
                break;
            }
        }

        // WA.exe's display ticked on through the frames its chat line held
        // the match: as many ticks reach the step after them.
        outcome.held_frames += held;

        if (held > 0 && carries_ticks && static_cast<std::size_t>(expected.input.display_ticks) < held) {
            fail(std::format("step {}: the chat line held the match {} displayed frames, WA.exe's display ticked {}",
                             index + 1, held, expected.input.display_ticks));
        }

        match_input.settle(live.match(), devices);
        chose = false;

        while (next < transitions.size() && transitions[next].frame <= live.match().data.frame.frame) {
            const Transition& transition = transitions[next++];
            if (!transition.menu) {
                static_cast<void>(devices.apply(controls::KeyEvent{.key = transition.key, .down = transition.down}));
                continue;
            }

            // Escape, then the choice confirmed.
            const bool opened = live.open_menu();
            live.confirm_menu();
            bool made = false;

            switch (transition.menu.value()) {
            case MenuChoice::SUDDEN_DEATH:
                made = live.force_sudden_death();
                break;
            case MenuChoice::DRAW:
                made = live.draw_round();
                break;
            case MenuChoice::QUIT:
                made = live.quit_round();
                break;
            }

            if (!opened || !made) {
                fail(std::format("frame {}: the menu does not offer the script's choice", transition.frame));
            }

            chose = true;
        }

        begin_displayed_frame();
        read_input();

        if (!live.unported().empty()) {
            fail(std::format("step {}: wh-match-engine ran {}", index, live.unported().front()));
        }
    }

    outcome.steps = index;

    // A choice after WA.exe's last step ended the round there: the engine
    // fades and stops without another step (WA.exe's run stops at that
    // step), and the recording is the live one's.
    if (chose && !outcome.failure) {
        while (live.phase() != EnginePhase::STOPPED && outcome.stop_frames < STOP_FRAME_LIMIT) {
            live.display_tick();
            static_cast<void>(live.frame(script_input));
            ++outcome.stop_frames;
        }

        if (live.phase() != EnginePhase::STOPPED) {
            fail("the menu's choice does not stop the engine");
        }
    }

    // The recording of the live match, played back as WA.exe plays a .WAgame
    // (wh::match_engine::play_back), must pass every sync point with WA.exe's
    // checksums: up to the first step whose state WA.exe changed outside
    // the engine, which no recording holds.
    if (!outcome.failure) {
        live.finish();
        const sim::MatchState& played = live.match();
        const protocol::commands::Stream stream = recording_stream(played.settings.logic_version);
        const auto encoded = encode_recording(live.take_recorded(), stream);
        REQUIRE(encoded.has_value());
        const auto body = protocol::wagame::decode_body(encoded.value(), stream);
        REQUIRE(body.has_value());
        auto again = recording::starting_state(match);
        REQUIRE(again.has_value());
        sim::MatchState& state = again.value();
        state.settings.plays_recording = true;
        state.settings.container_format = protocol::wagame::NEWEST_FORMAT;
        const PlaybackResult result = play_back(state, body.value(), match.start_checksum.value());
        outcome.played_back = result.sync_checks;
        const bool whole = !outcome.syncs_before_takeover.has_value();
        if (!result.start_checked || result.missing_checks != 0 ||
            (whole && (!result.finished || result.sync_checks != outcome.syncs)) ||
            (!whole && result.sync_checks < outcome.syncs_before_takeover.value())) {
            fail(std::format(
                "the recording plays back {} steps, {} sync points of {}, {} missing, finished {}, diverging at {}",
                result.steps, result.sync_checks, outcome.syncs, result.missing_checks, result.finished,
                result.divergence ? static_cast<std::int64_t>(result.divergence->step) : -1));
        }
    }

    return outcome;
}

Outcome check(std::string_view name, const std::filesystem::path& script, bool told_of_ticks = true) {
    const Outcome outcome = play(name, script, told_of_ticks);
    INFO(
        std::format("{}: {} steps, {} sync points ({} played back from the recording), {} reloads, {} taken over, "
                    "{} frames to the stop",
                    name, outcome.steps, outcome.syncs, outcome.played_back, outcome.reloads, outcome.takeovers,
                    outcome.stop_frames));

    if (outcome.failure) {
        FAIL(*outcome.failure);
    }

    CHECK(outcome.steps > 0);
    return outcome;
}

}  // namespace

TEST_CASE("human-jump plays live as WA.exe played it", "[parity]") { check("human-jump", "human/jump.csv"); }

TEST_CASE("human-backflip plays live as WA.exe played it", "[parity]") {
    check("human-backflip", "human/backflip.csv");
}

TEST_CASE("human-walk plays live as WA.exe played it", "[parity]") { check("human-walk", "human/walk.csv"); }

TEST_CASE("human-aim plays live as WA.exe played it", "[parity]") { check("human-aim", "human/aim.csv"); }

TEST_CASE("human-noop-keys plays live as WA.exe played it", "[parity]") {
    check("human-noop-keys", "human/negative.csv");
}

TEST_CASE("drowning plays live as WA.exe played it", "[parity]") { check("drowning", "no-weapons-death.csv"); }

TEST_CASE("drown-moving plays live as WA.exe played it", "[parity]") {
    check("drown-moving", "human/drown-moving.csv");
}

TEST_CASE("turn-change plays live as WA.exe played it", "[parity]") { check("turn-change", "no-weapons-input.csv"); }

TEST_CASE("fall-and-grave plays live as WA.exe played it", "[parity]") {
    check("fall-and-grave", "no-weapons-fall.csv");
}

TEST_CASE("combined-keys plays live as WA.exe played it", "[parity]") {
    check("combined-keys", "no-weapons-combined.csv");
}

TEST_CASE("slope plays live as WA.exe played it", "[parity]") { check("slope", "no-weapons-slope.csv"); }

TEST_CASE("high-jump plays live as WA.exe played it", "[parity]") { check("high-jump", "no-weapons-highjump.csv"); }

TEST_CASE("instant-replay plays live as WA.exe played it", "[parity]") {
    check("instant-replay", "no-weapons-replay.csv");
}

TEST_CASE("instant-replay-skip plays live as WA.exe played it", "[parity]") {
    // Space played the replay fast: the engine took display ticks itself,
    // and plays the same untold.
    // Outside the CHECKs: a missing dataset skips the case.
    const auto told = check("instant-replay-skip", "no-weapons-replay-skip.csv");
    CHECK(told.fast_ticks > 0);
    const auto untold = check("instant-replay-skip", "no-weapons-replay-skip.csv", false);
    CHECK(untold.fast_ticks == 0);
}

TEST_CASE("instant-replay-no-damage plays live as WA.exe played it", "[parity]") {
    check("instant-replay-no-damage", "no-weapons-replay-nodamage.csv");
}

TEST_CASE("bazooka plays live as WA.exe played it", "[parity]") { check("bazooka", "bazooka.csv"); }

TEST_CASE("bazooka-hit plays live as WA.exe played it", "[parity]") { check("bazooka-hit", "bazooka-hit.csv"); }

TEST_CASE("menu-draw plays live as WA.exe played it", "[parity]") { check("menu-draw", "menu-draw.csv"); }

TEST_CASE("menu-quit plays live as WA.exe played it", "[parity]") { check("menu-quit", "menu-quit.csv"); }

TEST_CASE("menu-sudden-death plays live as WA.exe played it", "[parity]") {
    check("menu-sudden-death", "menu-sudden-death.csv");
}

TEST_CASE("bazooka-panel plays live as WA.exe played it", "[parity]") { check("bazooka-panel", "bazooka-panel.csv"); }

TEST_CASE("bazooka-turned plays live as WA.exe played it", "[parity]") {
    check("bazooka-turned", "bazooka-turned.csv");
}

TEST_CASE("chat-line plays live as WA.exe played it", "[parity]") {
    const Outcome outcome = play("chat-line", "chat-line.csv", true);
    INFO(std::format("{} steps, {} sync points, {} displayed frames held, {} lines", outcome.steps, outcome.syncs,
                     outcome.held_frames, outcome.chat_lines));

    if (outcome.failure) {
        FAIL(*outcome.failure);
    }

    // A recorded match holds while the line is open and records its line;
    // an unrecorded one (a scripted match's) goes on.
    if (outcome.records) {
        CHECK(outcome.held_frames > 0);
        CHECK(outcome.chat_lines == 1);
    } else {
        CHECK(outcome.held_frames == 0);
    }
}

TEST_CASE("matches without keys play live as WA.exe played them", "[parity]") {
    for (const std::string_view name : {"sudden-death", "seed-3", "seed-0x9e3779b9", "first-second-picture"}) {
        check(name, {});
    }
}

// SPDX-License-Identifier: GPL-3.0-or-later
// A round's input as held actions, frame by frame, and the controls that play
// it again: the private recording stage records what the player held each
// frame (and the pointer's motion), and a play-out feeds those frames to the
// same producers against whatever state the match has reached. The frames are
// plain fixed-size values, so a transport or a file can encode them later
// without reaching into the controls.
#pragma once

#include <wh/controls/actions/action.hh>
#include <wh/controls/actions/action_reader.hh>
#include <wh/controls/commands/match_input.hh>
#include <wh/controls/devices/devices.hh>
#include <wh/controls/devices/pointer.hh>
#include <wh/controls/devices/pointer_button.hh>
#include <wh/controls/events/control.hh>
#include <wh/controls/events/key.hh>
#include <wh/controls/events/key_event.hh>
#include <wh/controls/events/pointer_motion.hh>
#include <wh/sim/command.hh>
#include <wh/sim/match/placement.hh>
#include <wh/sim/state/local_input.hh>
#include <wh/sim/state/match_state.hh>

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <vector>

namespace wh::controls {

inline constexpr std::size_t ACTION_WORDS = (ACTION_COUNT + 63) / 64;

// One frame's action bits, one bit per Action.
class ActionBits {
public:
    constexpr void set(Action action, bool value = true) {
        const auto index = static_cast<std::size_t>(std::to_underlying(action));
        if (index >= ACTION_COUNT) {
            return;
        }

        // The modulo keeps the compiler's bounds proof independent of the
        // value folded into an inlined out-of-range constant.
        const std::size_t word = (index / 64) % ACTION_WORDS;
        const std::uint64_t mask = std::uint64_t{1} << (index % 64);
        if (value) {
            words_[word] |= mask;
        } else {
            words_[word] &= ~mask;
        }
    }

    [[nodiscard]] constexpr bool test(Action action) const {
        const auto index = static_cast<std::size_t>(std::to_underlying(action));
        if (index >= ACTION_COUNT) {
            return false;
        }

        const std::size_t word = (index / 64) % ACTION_WORDS;
        return (words_[word] & (std::uint64_t{1} << (index % 64))) != 0;
    }

    [[nodiscard]] constexpr const std::array<std::uint64_t, ACTION_WORDS>& words() const { return words_; }

    [[nodiscard]] constexpr std::array<std::uint64_t, ACTION_WORDS>& words() { return words_; }

    friend bool operator==(const ActionBits&, const ActionBits&) = default;

private:
    std::array<std::uint64_t, ACTION_WORDS> words_{};
};

// One frame of a team's input: the actions held and those whose press
// auto-repeated during it, the pointer's motion, and the engine frame the
// controls saw. Everything in it is a fixed value the match never reaches.
struct ActionFrame {
    EngineFrame engine{};
    PointerMotion motion{};
    ActionBits held{};
    ActionBits repeated{};

    friend bool operator==(const ActionFrame&, const ActionFrame&) = default;
};

// A team's round input: one frame for each engine step the team played.
struct ActionLog {
    std::vector<ActionFrame> frames{};

    [[nodiscard]] bool empty() const { return frames.empty(); }

    [[nodiscard]] std::size_t size() const { return frames.size(); }

    friend bool operator==(const ActionLog&, const ActionLog&) = default;
};

// Samples the live input into ActionFrames: what the player's controls were
// held as, independently of the match state the producers read.
class ActionCapture {
public:
    // With `only_new_presses`, what is held before the first sample is no press
    // of this recording's, and is left out until it is let go: a Fire key still
    // down from before must not fire. Walking and aiming go on, as they do
    // from one turn to the next.
    explicit ActionCapture(const MatchInput& input, bool only_new_presses = false)
        : input_(&input)
        , only_new_presses_(only_new_presses) {}

    // The frame's held actions and the pointer's motion now. A held action
    // whose control took a new stroke since the last sample is repeated too.
    // A control another context took while it was down is no action's until
    // it is let go: the button that picked at the weapon panel does not fire
    // as the panel shuts.
    [[nodiscard]] ActionFrame sample(const Devices& devices, const EngineFrame& engine);

private:
    [[nodiscard]] static std::optional<PointerButton> pointer_button(Action action);

    const MatchInput* input_;
    std::array<std::uint32_t, CONTROL_COUNT> strokes_{};
    ActionBits was_held_{};
    ActionBits left_out_{};
    bool only_new_presses_ = false;
    bool sampled_ = false;
};

// The controls of one recorded team, playing an ActionLog against a match:
// each produce() takes the next frame, sets the synthetic controls it names,
// updates the match input (frame and produce) and returns the team's
// commands. The match tells input() its events as it does for a live team.
class RecordedInput {
public:
    // `team` is the only team this input produces for; `player` is its
    // player when it is not the match's local player.
    explicit RecordedInput(ActionLog log, std::int32_t team, std::optional<std::int32_t> player = std::nullopt,
                           bool own_panel = true, bool mouse_bound = true);

    // One more frame at the log's end: a recording under way plays its frames
    // as it takes them.
    void push(const ActionFrame& frame) { log_.frames.push_back(frame); }

    // The same controls play `log` from its first frame, every key let go:
    // what they know of the match, such as a weapon's cursor, an open panel or
    // a detonation owed, stays as the log before left it.
    void restart(ActionLog log);

    // A step in which the team plays no frame: the controls take in what the
    // match told them and make no command.
    void listen(const sim::MatchState& match) { input_.settle(match, devices_); }

    // Whether the player sees and hears this input: what its frames ask of the
    // screen and its panel's cues are kept for input()'s takers. Without it
    // they are dropped.
    void set_shown(bool shown) { shown_ = shown; }

    // Synthesizes this machine's devices for the next frame and updates the
    // match input's cursor/panel frame. No-op once the frame is applied.
    void frame(const sim::MatchState& match);

    // Produces the current frame's commands and moves to the next frame.
    [[nodiscard]] std::vector<sim::Command> produce(const sim::MatchState& match);

    // The current frame's cursor input, whether asked before or after
    // produce: keys after produce keep the produced frame's devices rather
    // than moving on to the next frame.
    [[nodiscard]] sim::LocalInput keys(const sim::MatchState& match);

    [[nodiscard]] std::vector<sim::PlacementProbe> take_probes() { return input_.take_probes(); }

    [[nodiscard]] MatchInput& input() { return input_; }

    [[nodiscard]] const MatchInput& input() const { return input_; }

    [[nodiscard]] std::size_t frame_index() const { return next_; }

    [[nodiscard]] bool done() const { return next_ >= log_.frames.size(); }

    [[nodiscard]] const ActionLog& log() const { return log_; }

private:
    [[nodiscard]] const ActionFrame& current() const;

    void apply(const sim::MatchState& match);

    ActionLog log_;
    std::size_t next_ = 0;
    bool applied_ = false;
    bool finished_ = false;
    bool shown_ = false;
    Devices devices_;
    MatchInput input_;
};

}  // namespace wh::controls

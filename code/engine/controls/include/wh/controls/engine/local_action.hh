// SPDX-License-Identifier: GPL-3.0-or-later
// What this machine's keys and pointer ask of the front end on a displayed
// frame: the playback's speed and stepping, the screen's modes, the chat
// line's opening and scrolling, and the camera. None of it is the match's
// (the simulation reads only commands and sim::LocalInput); the front end
// applies each to its own state, in order.
//
// WA.exe does all of it in place on the match's own state (the engine's keys,
// the manager's messages CAMERA_POINTER and DISPLAY_FRAME, the cursor's POINTER_MOVED); each action says what
// it moves.
#pragma once

#include <array>
#include <cstdint>
#include <string>
#include <variant>

namespace wh::controls {

// The playback runs at a new speed and free: the match's time runs at
// time_scale over time_base of the settings' frame time scale, which the
// sound's rate follows.
struct PlaybackSpeed {
    std::int32_t time_scale = 0;
    std::int32_t time_base = 0;
    friend bool operator==(const PlaybackSpeed&, const PlaybackSpeed&) = default;
};

// S: one frame further at full speed, the time scale and base both 1, the
// engine's step state one more.
struct FrameStep {
    friend bool operator==(const FrameStep&, const FrameStep&) = default;
};

// M: the frame a restart plays fast to set to this frame.
struct MarkFrame {
    std::uint32_t frame = 0;
    friend bool operator==(const MarkFrame&, const MarkFrame&) = default;
};

// Shift with R: the mark cleared, so a restart plays from the start at speed.
struct ClearMark {
    friend bool operator==(const ClearMark&, const ClearMark&) = default;
};

// R while a recording plays back alone: the recording from its start, its
// commands read again from the first.
struct RestartPlayback {
    friend bool operator==(const RestartPlayback&, const RestartPlayback&) = default;
};

// R during an instant replay: the replay once more when it ends, the engine's
// step state one more while it steps.
struct ReplayAgain {
    friend bool operator==(const ReplayAgain&, const ReplayAgain&) = default;
};

// Space while a recording plays back alone: to its end.
struct SkipPlayback {
    friend bool operator==(const SkipPlayback&, const SkipPlayback&) = default;
};

// Space during an instant replay: its slow motion ends. The match's part goes
// in sim::LocalInput (MatchInput::local_input); the front end stops the
// untracked sounds, runs at full speed (a time scale of 0x10000 over the
// settings' time base) and free.
struct EndReplaySlowdown {
    std::int32_t time_base = 0;
    friend bool operator==(const EndReplaySlowdown&, const EndReplaySlowdown&) = default;
};

// The screen's modes: Insert the background (next_background()), Delete the
// worms' labels (next_worm_labels()), Alt+Delete the see-through name and
// health tags (Options\InfoTransparency), Shift+Alt+Delete the precise clocks
// (Options\InfoSpy).
enum class ScreenMode : std::uint8_t {
    BACKGROUND,
    WORM_LABELS,
    TRANSPARENT_LABELS,
    PRECISE_CLOCKS,
};

struct CycleScreenMode {
    ScreenMode mode = ScreenMode::BACKGROUND;
    friend bool operator==(const CycleScreenMode&, const CycleScreenMode&) = default;
};

// PageDown with the chat line closed: it opens, the typed text so far dropped.
struct OpenChat {
    friend bool operator==(const OpenChat&, const OpenChat&) = default;
};

// The chat line may not open now: sound 120 on channel 8.
struct ChatRefused {
    friend bool operator==(const ChatRefused&, const ChatRefused&) = default;
};

// The chat's entry line is cleared once a match without a network starts.
struct ClearChatLine {
    friend bool operator==(const ClearChatLine&, const ClearChatLine&) = default;
};

// Shift+Delete: the teams' energy bars slide out of sight, or back in (message
// 132 toggles them; they start as the front end's Options\EnergyBar).
struct ToggleEnergyBars {
    friend bool operator==(const ToggleEnergyBars&, const ToggleEnergyBars&) = default;
};

// The pointer moves the camera (the manager's message CAMERA_POINTER): its target moves by
// whole pixels, saturating, and the camera's rest is set to 100.
struct CameraPan {
    std::int32_t dx = 0;
    std::int32_t dy = 0;
    friend bool operator==(const CameraPan&, const CameraPan&) = default;
};

// The cursor moved between steps: the camera keeps it in its focus box around
// the cursor, unless Scroll Lock holds the camera.
struct FollowCursor {
    std::int32_t x = 0;  // 16.16
    std::int32_t y = 0;
    friend bool operator==(const FollowCursor&, const FollowCursor&) = default;
};

// The cursor moved between steps by the team's message POINTER_MOVED turns the arrow of a
// weapon without a direction away from the map's right edge, as message AIM_POSITION
// does: the cursor's x after the map's clamps, before the girder keeps it in
// view.
struct CursorArrowFaces {
    std::int32_t team = 0;
    std::int32_t x = 0;  // 16.16
    friend bool operator==(const CursorArrowFaces&, const CursorArrowFaces&) = default;
};

// What the chat line's commands report, by the language string WA.exe shows.
enum class ChatStatusKind : std::uint8_t {
    UNKNOWN_COMMAND,  // GAME_UNKNOWN_COMMAND (1746)
    UNKNOWN_PLAYER,   // GAME_UNKNOWN_MACHINE (1747), the name after it
    NO_MESSAGE,       // GAME_NO_MESSAGE (1748)
    NO_PLAYER,        // GAME_NO_MACHINE (1749)
    WRONG_GROUP,      // GAME_WRONGGROUP (1755)
    LOCAL_TIME,       // LOCAL_TIME (56), then the time as yyyy-mm-dd hh:mm:ss
    BOING_SOUND,      // "RubberWorm boing sound is now ", then ON or OFF
};

struct ChatStatus {
    ChatStatusKind kind = ChatStatusKind::UNKNOWN_COMMAND;
    std::string argument{};  // the name, or ON and OFF; the internal charset
    friend bool operator==(const ChatStatus&, const ChatStatus&) = default;
};

// The chat line's sounds on channel 8: 116 as it takes a key, 117 as it loses a
// character.
enum class ChatCue : std::uint8_t {
    TYPED,
    DELETED,
};

struct ChatSound {
    ChatCue cue = ChatCue::TYPED;
    friend bool operator==(const ChatSound&, const ChatSound&) = default;
};

// /map and its other names: the map saved as a PNG and the outcome reported
// ("Map snapshot saved to file " and its name, or "Failed to take a snapshot of
// the map").
struct SaveMapSnapshot {
    friend bool operator==(const SaveMapSnapshot&, const SaveMapSnapshot&) = default;
};

// The chat line shut: PageUp, Tab, the panel's choice, or a movement key with
// nothing typed. The phone's countdown is cleared with it.
struct CloseChat {
    friend bool operator==(const CloseChat&, const CloseChat&) = default;
};

// The history's shutting key, whether or not it was shown: the phone's
// countdown is cleared.
struct CloseChatHistory {
    friend bool operator==(const CloseChatHistory&, const CloseChatHistory&) = default;
};

using LocalAction =
    std::variant<PlaybackSpeed, FrameStep, MarkFrame, ClearMark, RestartPlayback, ReplayAgain, SkipPlayback,
                 EndReplaySlowdown, CycleScreenMode, OpenChat, ChatRefused, ClearChatLine, ToggleEnergyBars, CameraPan,
                 FollowCursor, CursorArrowFaces, ChatStatus, ChatSound, SaveMapSnapshot, CloseChat, CloseChatHistory>;

// The playback speeds of digits 1 to 9, then with 0 held, as twice the speed.
inline constexpr std::array<std::uint16_t, 18> PLAYBACK_SPEEDS{2,  3,  4,  6,   8,   12,  16,  24,  32,
                                                               48, 64, 96, 128, 192, 256, 384, 512, 768};

// The background mode after Insert: 0..5, past 3 when the smooth gradient is
// off.
[[nodiscard]] constexpr std::int32_t next_background(std::int32_t mode, bool smooth_gradient_off) {
    constexpr std::int32_t GRADIENT = 3;
    constexpr std::int32_t LAST = 5;
    ++mode;

    if (smooth_gradient_off && mode == GRADIENT) {
        ++mode;
    }

    return mode > LAST || mode < 0 ? 0 : mode;
}

// The worms' labels after Delete: 0..3, 0..2 with compact labels.
[[nodiscard]] constexpr std::int32_t next_worm_labels(std::int32_t mode, bool compact) {
    constexpr std::int32_t LAST = 3;
    ++mode;
    return mode > (compact ? LAST - 1 : LAST) ? 0 : mode;
}

}  // namespace wh::controls

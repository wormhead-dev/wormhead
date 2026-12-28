// SPDX-License-Identifier: GPL-3.0-or-later
// One machine's input to a match: after every step it turns this machine's
// players' actions into the commands of the next step, as WA.exe's teams do
// when the engine sends message PRODUCE_INPUT. It reads the match and never writes it; it
// keeps what WA.exe keeps of the input outside the match: the edge model's
// reader, the pointer, the focus stacks, the cursor and each team's latches.
//
// It watches the match too: the turn's start, a worm freed and the turn's end
// take and give up the team's places in the focus stacks and reset its latches,
// and the cursor is moved, taken up and put down, as WA.exe's team handler does
// for this machine's teams. Hand it to step() as the observer.
#pragma once

#include <wh/controls/actions/action_reader.hh>
#include <wh/controls/commands/cursor.hh>
#include <wh/controls/commands/team_input.hh>
#include <wh/controls/devices/devices.hh>
#include <wh/controls/devices/pointer.hh>
#include <wh/controls/engine/chat_line.hh>
#include <wh/controls/engine/local_action.hh>
#include <wh/controls/focus/focus_stacks.hh>
#include <wh/controls/panel/weapon_panel.hh>
#include <wh/sim/events/cursor.hh>
#include <wh/sim/events/local_request.hh>
#include <wh/sim/events/weapon_chosen.hh>
#include <wh/sim/match.hh>
#include <wh/sim/match/placement.hh>
#include <wh/sim/match_observer.hh>
#include <wh/sim/messages/crate_collected.hh>
#include <wh/sim/messages/team_message.hh>
#include <wh/sim/messages/weapon_used.hh>
#include <wh/sim/state/local_input.hh>
#include <wh/sim/state/match_state.hh>

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

namespace wh::controls {

struct ProduceContext;

// What the engine and the front end say of a displayed frame, and of the
// engine's keys after it.
struct EngineFrame {
    // The frame's share of a step, 16.16, which eases the panel's slide.
    std::int32_t elapsed = 0;
    // The engine's step state: -1 while it runs free, from 0 while it steps a
    // frame at a time. A match starts free unless its settings ask otherwise,
    // which the game never does; the menu's end and the round's set it free
    // again.
    std::int32_t step_state = -1;
    // The engine plays a recording: the cursor is not moved, and the engine's
    // keys steer the playback.
    bool plays_back = false;
    // The engine records the match. Offline and without it, an open chat line
    // is no console and nothing reads it: its keyboard place keeps the teams'
    // keys off, as in WA.exe.
    bool records = false;
    // The match runs over a network.
    bool online = false;
    // R asked for the instant replay once more.
    bool replay_again = false;
    // The pointer's motion that starts moving a camera at rest, squared pixels,
    // from the player's options: see camera_unlock_threshold.
    std::int32_t pan_threshold = 0;
    // The camera's rest: 0 with the camera at rest, above while the pointer has
    // just moved it, below while it may not.
    std::int32_t camera_rest = 0;
    // The round's end phase: in its second (2) a network match's chat line
    // waits.
    std::int32_t phase = 0;

    friend bool operator==(const EngineFrame&, const EngineFrame&) = default;
};

// Options\CameraUnlockMouseSpeed when the registry has none.
inline constexpr std::int32_t DEFAULT_CAMERA_UNLOCK_SPEED = 16;

// The pan threshold of a CameraUnlockMouseSpeed, as the game stores it: kept to
// 0..0xB504, then squared.
[[nodiscard]] constexpr std::int32_t camera_unlock_threshold(std::int32_t speed) {
    constexpr std::int32_t FASTEST = 0xB504;

    if (static_cast<std::uint32_t>(speed) > static_cast<std::uint32_t>(FASTEST)) {
        speed = speed < 0 ? 0 : FASTEST;
    }

    return speed * speed;
}

// The phase a network match's chat line waits in.
inline constexpr std::int32_t CHAT_WAITING_PHASE = 2;

class MatchInput final : public sim::MatchObserver {
public:
    // The teams of a match, numbered from 1.
    static constexpr std::size_t TEAM_SLOTS = 6;

    // The pointer's buttons are the mouse's and the controls the reader's
    // bindings give POINTER_PRIMARY, POINTER_SECONDARY and POINTER_TERTIARY.
    explicit MatchInput(ActionReader reader);

    // The reader's queries and contexts. New bindings go through
    // set_bindings, which the pointer's buttons follow.
    [[nodiscard]] ActionReader& reader() { return reader_; }

    [[nodiscard]] const ActionReader& reader() const { return reader_; }

    // New bindings for the reader, and the pointer's buttons from them.
    void set_bindings(BindingSet bindings);

    [[nodiscard]] Pointer& pointer() { return pointer_; }

    [[nodiscard]] const Pointer& pointer() const { return pointer_; }

    [[nodiscard]] FocusStacks& focus() { return focus_; }

    // Escape's press (action 35), taken: the engine's timing and the open menu
    // ask it before the frame's input, whatever holds the focus.
    [[nodiscard]] bool menu_key(Devices& devices);
    // MENU_BACK's press, taken: the front end asks it while the pause menu
    // is open, which the menu's place in the focus stacks keeps from the
    // match's actions on the same controls.
    [[nodiscard]] bool menu_back(Devices& devices);

    [[nodiscard]] Cursor& cursor() { return cursor_; }

    [[nodiscard]] WeaponPanel& panel() { return panel_; }

    // The panel font's line height (font 15's, which the panel's height
    // counts); the front end's, before the match starts.
    void set_panel_line_height(std::int32_t height) { line_height_ = height; }

    // The front end draws the weapon panel itself (its own HUD): while the
    // panel is open the PANEL actions move its lit cell, pick and close it,
    // taking their controls from the actions under them (the arrows no
    // longer walk and close it), and its picks asked for (WeaponPanel::
    // ask_pick) are taken. WA.exe's panel has none of this.
    void set_own_panel(bool own);

    [[nodiscard]] bool own_panel() const { return own_panel_; }

    // The reader's contexts as another input's `panel` has them: the controls
    // a round's recording is read with mean what that round's own panel
    // makes of them. Without a panel of its own, nothing changes.
    void follow_panel(const WeaponPanel& panel);

    // The pointer's buttons are the bindings' controls alone: the mouse's
    // own buttons, which WA.exe's pointer reads whatever its keys, are
    // theirs only where the bindings name them, so a front end may move
    // them.
    void set_mouse_bound(bool bound);

    // What the panel asked the front end to play since the last take.
    [[nodiscard]] std::vector<PanelCue> take_cues() { return std::exchange(cues_, {}); }

    // What the displayed frames asked the front end to do since the last
    // take, in order.
    [[nodiscard]] std::vector<LocalAction> take_local_actions() { return std::exchange(actions_, {}); }

    // The chat line as the engine's keys left it; its line counts, its peers
    // and their F-keys are the front end's.
    [[nodiscard]] ChatLine& chat() { return chat_; }

    [[nodiscard]] const ChatLine& chat() const { return chat_; }

    // The front end's font and clipboard for the chat line (none: nothing
    // typed is taken).
    void set_chat_host(const ChatHost* host) { chat_host_ = host; }

    // The host's line changed its width (a viewer's zoom; WA.exe's screen
    // keeps its size): the line scrolled again from its start to keep the
    // cursor in view.
    void chat_line_resized();

    // The chat messages (command 15) sent since the last take, for the
    // engine's queue: the network sends them, and every machine shows them.
    [[nodiscard]] std::vector<sim::Command> take_chat() { return std::exchange(chat_messages_, {}); }

    // The placement queries the last produce's clicks made of the team's
    // worm (the Teleport's, a worm waiting to be placed): WA.exe makes them
    // of the match itself, which keeps what they leave, so the engine asks
    // them again of its match (sim::probe_placement) before the step.
    [[nodiscard]] std::vector<sim::PlacementProbe> take_probes() { return std::exchange(probes_, {}); }

    // The player is away, which /away sets and typing clears.
    [[nodiscard]] bool away() const { return away_; }

    // Home holds the camera where it is (written each frame the chat line is
    // shut).
    [[nodiscard]] bool camera_held() const { return camera_held_; }

    // The camera follows the pointer, with the left button down or Scroll Lock
    // on and the camera not held.
    [[nodiscard]] bool camera_tracking() const { return camera_tracking_; }

    // The panel chose a weapon; the engine's keys clear it.
    [[nodiscard]] bool panel_chose() const { return panel_chose_; }

    void clear_panel_chose() { panel_chose_ = false; }

    // A team's input state, 1..team_slots.
    [[nodiscard]] TeamInput& team(std::int32_t team);

    // The player this machine plays: the match's own unless one is named, as a
    // tool playing a replayed player's keys or a spectator taking a player over
    // does. A player named plays live, even in a match
    // set up to play a recording.
    void set_player(std::optional<std::int32_t> player) { player_ = player; }

    // Only `team` supplies input; every other team gets none (the private
    // recording copy and a play-out of one team's recorded actions).
    void set_only_team(std::optional<std::int32_t> team) { only_team_ = team; }

    [[nodiscard]] std::int32_t player(const sim::MatchState& match) const {
        return player_.value_or(match.settings.local_player);
    }

    // This machine plays a recording, unless a player is named.
    [[nodiscard]] bool playback(const sim::MatchState& match) const {
        return !player_.has_value() && match.settings.plays_recording;
    }

    // This machine's player is away, so its teams skip their turns and place
    // their worms by themselves.
    void set_away(bool away) { away_ = away; }

    // The turn's start and end, a worm freed and the cursor's moves, as the
    // step tells them.
    void on_event(const sim::MatchEvent& event) noexcept override;

    // What the team handler does with this machine's input during the step,
    // for the events the step told: call it after step() returns, before the
    // input that came after the step reaches the devices. produce() settles
    // first itself.
    void settle(const sim::MatchState& match, Devices& devices);

    // This machine's key requests for the next step, the presses WA.exe asks
    // for while the step runs (sim::LocalInput): the turn's team's R, while its
    // keyboard place is on top, and the manager's R and Space, while its own
    // is. Asking takes nothing: a request the step takes comes back as a
    // LocalRequestTaken event, and settle() takes the press then. Space taken
    // by the engine's keys on a displayed frame since the last step ends the
    // replay's slow motion. The engine's queue is the caller's (queue_drained
    // stays true).
    [[nodiscard]] sim::LocalInput local_input(const sim::MatchState& match, const Devices& devices) const;

    // Message PRODUCE_INPUT after a step: each team's input in the match's order. The
    // commands are WA.exe's, in its order, with its payloads.
    [[nodiscard]] std::vector<sim::Command> produce(const sim::MatchState& match, Devices& devices);

    // A displayed frame, in the game's order: Home's hold on the camera; the
    // engine's message DISPLAY_FRAME (each team's turn at the panel's state, the
    // manager's at the panel and the energy bars' key, the panel's refresh);
    // 131 (the cursor following the pointer between steps); 130 (the pointer
    // moving the camera); then the engine's keys. It settles first.
    void frame(const sim::MatchState& match, Devices& devices, const EngineFrame& engine);

    // What the last settle and produce reached that wh-controls has not ported
    // yet, once each time it was reached; empty when everything they did is
    // WA.exe's.
    [[nodiscard]] const std::vector<std::string_view>& unported() const { return unported_; }

private:
    // What the team handler does for this machine's input, in the step's
    // order.
    using TeamReaction = std::variant<sim::TurnStarts, sim::WormFree, sim::TurnEnds, sim::CursorTaken,
                                      sim::CursorReleased, sim::CursorPlaced, sim::CursorKeptInView, sim::WeaponChosen,
                                      sim::CrateCollected, sim::WeaponUsed, sim::DetonateQueued>;
    using Reaction = std::variant<TeamReaction, sim::LocalRequestTaken>;

    // The pointer's buttons from the reader's bindings.
    void bind_pointer();
    void react(const sim::MatchState& match, Devices& devices, const Reaction& reaction);
    // The producers' view of this machine's state.
    [[nodiscard]] ProduceContext context(const sim::MatchState& match, Devices& devices,
                                         std::vector<sim::Command>& commands);
    // The panel's part of a team's reaction (to messages CRATE_COLLECTED, SELECT_WEAPON,
    // TURN_STARTS, TURN_ENDS and WEAPON_USED).
    void react_panel(const sim::MatchState& match, const sim::Team& team, bool local, const TeamReaction& reaction);
    // Whether the action would be pressed once now, asking a copy.
    [[nodiscard]] bool would_press(const Devices& devices, Action action) const;

    ActionReader reader_;
    Pointer pointer_;
    FocusStacks focus_;
    FocusHandle manager_keyboard_;  // the manager's place
    FocusHandle manager_pointer_;   // the manager's place in the pointer's stack, at 0
    WeaponPanel panel_;
    bool own_panel_ = false;
    bool mouse_bound_ = false;
    std::int32_t line_height_ = 0;
    std::vector<PanelCue> cues_;
    bool panel_chose_ = false;
    std::vector<LocalAction> actions_;
    ChatLine chat_;
    const ChatHost* chat_host_ = nullptr;
    std::vector<sim::Command> chat_messages_;
    std::vector<sim::PlacementProbe> probes_;
    bool camera_held_ = false;
    bool camera_tracking_ = false;
    // The frame Space ended the replay's slow motion on, for the next step
    // (sim::LocalInput::slowdown_ended).
    std::optional<std::uint32_t> slowdown_ended_;
    Cursor cursor_;
    std::array<TeamInput, TEAM_SLOTS> teams_{};
    std::optional<std::int32_t> player_;
    std::optional<std::int32_t> only_team_;
    bool away_ = false;
    bool settled_ = false;  // settle() ran since the last produce
    bool started_ = false;  // the cursor was put in the map's middle
    std::vector<Reaction> reactions_;
    std::vector<std::string_view> unported_;
};

}  // namespace wh::controls

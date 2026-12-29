// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <wh/assets/game_files/builtin_schemes.hh>
#include <wh/assets/load_step.hh>
#include <wh/controls/actions/binding_set.hh>
#include <wh/controls/commands/recorded_input.hh>
#include <wh/controls/devices/devices.hh>
#include <wh/game/maps/match_map.hh>
#include <wh/game/match/match_look.hh>
#include <wh/game/match/match_teams.hh>
#include <wh/game/rounds/lost_turn.hh>
#include <wh/game/rounds/offline_round.hh>
#include <wh/game/rounds/online_round.hh>
#include <wh/game/rounds/played_round.hh>
#include <wh/game/rounds/recording_name.hh>
#include <wh/game/schemes/match_scheme.hh>
#include <wh/game/world/draw_backend.hh>
#include <wh/game/world/picture_sizes.hh>
#include <wh/protocol/session/round_exchange.hh>
#include <wh/protocol/session/round_messages.hh>
#include <wh/renderer/gpu/effects.hh>
#include <wh/renderer/gpu/layers.hh>
#include <wh/renderer/palette/palette.hh>

#include <cstddef>
#include <cstdint>
#include <expected>
#include <filesystem>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace wh::sound {
class MatchSound;
}  // namespace wh::sound

namespace wh::game {

namespace test {
struct MatchAccess;
}  // namespace test

struct MatchPlay;

// The Escape menu's picture that takes the pointer: none while it is closed,
// the menu, or the confirmation of a choice in it.
enum class EscapeMenuShown : std::uint8_t {
    NONE,
    MENU,
    CONFIRMATION,
};

// Why a match stopped playing.
enum class MatchEnd : std::uint8_t {
    ROUND_ENDED,
    // The recording is played, and the engine has taken all the steps of its
    // own it takes after one.
    RECORDING_ENDED,
    // A step the sim doesn't do yet: what follows wouldn't be WA's.
    UNPORTED_STEP,
    // The host disconnected or outran the client's round window during an
    // online simultaneous match (uncounted, no winner).
    HOST_LOST,
};

// What Match setup chose for a match this machine plays.
struct LocalChoices {
    MatchScheme scheme;
    MatchTeams teams;
    MatchMapSource map;
    // WA's rolling seed as the match starts, which the match's random draws
    // start from: the machine's random bits. A map of the map library takes its
    // own seed instead (LibraryMap::seed).
    std::uint32_t rolling_seed = 0;
    // The game's WORMHEAD rules block, empty for WA's rules.
    std::vector<std::uint8_t> wormhead_rules{};
};

// The choices an offline match's next round starts on: `played`'s, with
// `rolling_seed`, the seed Match::finish_offline() gave, as its rolling seed
// and as a library map's own seed, which WA's offline screen picks anew after
// each round.
[[nodiscard]] LocalChoices next_round_choices(const LocalChoices& played, std::uint32_t rolling_seed);

// One team's round input for a recording stage's play-out: the team's number
// (1-based) and its held-action frames.
struct RoundInput {
    std::int32_t team = 0;
    controls::ActionLog frames{};
};

using RoundInputs = std::vector<RoundInput>;

// What a match's loading tells as it goes, on the thread that loads it: the
// steps WA.exe's loading screen counts (match_engine::LoadProgress), as its
// loaders make them.
struct MatchLoadSteps {
    // The match is set up, its land made, as WA's front end makes it before
    // the loading screen shows: `total` steps are to come.
    std::function<void(std::int32_t total)> set_up{};
    // The match's sound is loaded, before the steps of its art: the loading
    // screen's ticks are heard on it.
    std::function<void(const std::shared_ptr<sound::MatchSound>&)> heard{};
    assets::LoadStep step{};
};

// A frame of a match: what its backend drew, the colours it is shown in, on
// the SDL backend the layer each op draws, and the frame's lights and
// particles for the effects. With a HUD on its own picture (PictureSizes),
// `hud` is what the backend drew on that, and `drawn` the world without it.
struct MatchFrame {
    WorldPixels drawn;
    std::optional<WorldPixels> hud;
    renderer::Palette palette{};
    std::vector<renderer::gpu::LayerMark> layers;
    renderer::gpu::EffectInputs effects;
};

// A match the match engine plays, as many engine frames a displayed frame as
// WA.exe's timing makes due: a recorded one, at the speed its keys set, or
// one this machine plays with its keyboard, mouse and gamepads, as
// wh-controls reads them. Once shown, its world is drawn as WA.exe draws it
// (MatchWorld). Its sounds are WA's, from the game's files.
class Match {
public:
    // The .WAgame in `file`, set up from its header and map with the game's
    // files in `game_folder` and its built-in schemes, `builtins`. The player
    // steers its playback with `bindings`: the digits' speeds and S's frame
    // step, and the screen's keys. `steps` hears its loading.
    [[nodiscard]] static std::expected<Match, std::string> load(const std::filesystem::path& file,
                                                                const std::filesystem::path& game_folder,
                                                                const assets::BuiltinSchemes& builtins,
                                                                const controls::BindingSet& bindings,
                                                                const MatchLoadSteps& steps = {});

    // The match Match setup chose, its teams this machine's, set up with the
    // game's files in `game_folder` as WA's offline screen starts one: its map
    // a generated map's file (data\current.thm), its scheme the built-in one
    // of `builtins` it was stepped from (live_request). The player plays with
    // `bindings`. `steps` hears its loading.
    [[nodiscard]] static std::expected<Match, std::string> start(const LocalChoices& choices,
                                                                 const std::filesystem::path& game_folder,
                                                                 const assets::BuiltinSchemes& builtins,
                                                                 const controls::BindingSet& bindings,
                                                                 const MatchLoadSteps& steps = {});

    // The next round of the offline match whose round `before` the match goes
    // on from, the match's `rounds_before`-th round, as WA's offline screen
    // starts it: its request the next one after `before`'s
    // (sim::setup::next_round_request), on the map, seed and rolling seed of
    // `choices`, which are what Match setup chose with the seed
    // finish_offline() gave. The player plays with `bindings`. `steps` hears
    // its loading.
    [[nodiscard]] static std::expected<Match, std::string> start_next(
        const LocalChoices& choices, const PlayedRound& before, std::int32_t rounds_before,
        const std::filesystem::path& game_folder, const assets::BuiltinSchemes& builtins,
        const controls::BindingSet& bindings, const MatchLoadSteps& steps = {});

    // A round of an online match, set up with the game's files in
    // `game_folder` and its built-in schemes, `builtins`, as WA's lobby
    // starts one (match_setup::online_request),
    // its commands this machine's keys and the peers' over a session on the
    // round's links, which the session holds until finish_online(). The
    // player plays with `bindings`. Its land is made, its sound not loaded:
    // load_sound(), or show() loads it.
    [[nodiscard]] static std::expected<Match, std::string> start_online(const OnlineRound& round,
                                                                        const std::filesystem::path& game_folder,
                                                                        const assets::BuiltinSchemes& builtins,
                                                                        const controls::BindingSet& bindings);

    Match(Match&&) noexcept;
    Match& operator=(Match&&) noexcept;
    ~Match();

    // The steps WA.exe's loading screen counts for the match
    // (match_engine::LoadProgress::total_steps).
    [[nodiscard]] std::int32_t load_total() const;

    // An online round's sound, loaded from the game's files on the thread
    // that loads it, `steps` hearing its loading: the sound's steps, and the
    // sound once loaded. Once, before load_art() and show().
    [[nodiscard]] std::expected<void, std::string> load_sound(const MatchLoadSteps& steps = {});

    // How an online round tells its peers the percent its loading screen
    // publishes, on the app's thread while the round loads on another: the
    // percent sent at once, and the session serviced up to `now_ms`. It touches
    // only the round's session, which the loading doesn't, and is used no more
    // once the match is taken. None for a match that isn't online.
    using LoadingPeers = std::function<void(std::int32_t percent, std::uint64_t now_ms)>;
    [[nodiscard]] LoadingPeers loading_peers();

    // The pictures the match is drawn with, built from the game's files for
    // a screen `width` pixels wide ahead of show(), on the thread that loads
    // it: `step` hears the steps of the loading the art makes. Once, before
    // show().
    [[nodiscard]] std::expected<void, std::string> load_art(std::int32_t width, const assets::LoadStep& step = {});

    // From here on the match is drawn, for a screen `width` by `height`
    // pixels, with the pictures load_art() built or, without them, built now,
    // and the player's `look`, by the backend set last (the SDL backend's at
    // first); its music starts. Once, and before the match's first step: its
    // world hears every step.
    [[nodiscard]] std::expected<void, std::string> show(std::int32_t width, std::int32_t height, const MatchLook& look);

    // A shown match's pictures are of `sizes` from the next frame on, on
    // GPU targets resized in place, which keep the pictures they hold. WA's
    // HUD with a size is on a picture of its own, placed as on a screen of
    // that size: one shown over the world's, larger or smaller than the
    // world is shown.
    void resize(const PictureSizes& sizes);

    // A shown match's next frame is for a GPU that holds none of its
    // pictures, one a frame failed to draw on: it sends each again.
    void forget();

    // A shown match's fade in from black is over at once: its next frame is
    // in full colour, where WA fades a match's first frames in from black.
    // WORMHEAD's own way into a match shows it beneath the menu as the menu
    // goes. Only the frames change, never the match.
    void skip_fade_in();

    // A match drawn by SDL keeps its colours as its round ends, where WA
    // fades the screen to black: in WORMHEAD's own way out of a match, the
    // menu closes in over its last picture. Only the frames change, never the
    // match, and its sounds fade out as WA's do. The CPU fades it as WA.exe
    // does.
    void keep_colour_at_end() { keeps_colour_ = true; }

    // Drawn by `backend` from the next frame on, shown or not yet. Another
    // backend's frames are for a GPU that holds none of the match's
    // pictures.
    void set_backend(DrawBackend backend);

    // The backend set last; the SDL backend at first.
    [[nodiscard]] DrawBackend backend() const;

    // The look a shown match is drawn with now: the one it was shown with,
    // as its screen keys changed it. None before it is shown.
    [[nodiscard]] std::optional<MatchLook> look() const;

    // The engine frames due by `now_ms`, in the app's milliseconds; none
    // once the match has ended. The display's ticks go on. A match this
    // machine plays reads `devices` first, as a frame shown reads them: the
    // keys pressed since the last frame, and the pointer's moves. A
    // simultaneous online match drives its rounds around the frame: it starts
    // the recording stage as a round takes commits, submits the recording
    // once it is done, and plays the round out when its exchange has closed
    // it.
    void advance(std::uint64_t now_ms, controls::Devices& devices);

    // The window is minimized, or shown again. A match this machine plays
    // runs no engine frame and no tick of its display while it is, as WA's
    // doesn't, so its round's end waits too, and `devices` let go of the
    // cursor and the keys held; shown again, they hold the cursor and read
    // the keyboard back, and the clock goes on with no catching up. A
    // recording plays on.
    void set_minimized(bool minimized, controls::Devices& devices);
    [[nodiscard]] bool minimized() const;

    // A shown match's camera moves by `dx` and `dy` of its pixels, as the
    // pointer moves WA.exe's: it stays there two seconds after the last
    // move, then follows the match again.
    void pan_camera(std::int32_t dx, std::int32_t dy);

    // WORMHEAD's own line, `text`, in the game's font under the board of the
    // frames from now on; empty for none. It has room for 32 characters, and
    // what is over is cut. Only a simultaneous online match shows it: any other is
    // drawn as WA.exe draws it.
    void show_wormhead_phase(std::string&& text);

    // The match as it is now. Every frame of ops must reach the GPU, which
    // keeps the pictures the next one reads. No ops while not shown.
    [[nodiscard]] MatchFrame frame();

    // Empty while the match plays.
    [[nodiscard]] std::optional<MatchEnd> end() const;

    // Starts the private recording stage from the match as it is now (the
    // round's start): the real match, its land, view and sound stay as they
    // are while the private copy runs. Fails for a recording, a non-simultaneous
    // online round, a simultaneous round not accepting a commit, or once
    // play-out or the stage is active.
    [[nodiscard]] std::expected<void, std::string> start_recording_stage();
    // Whether the private recording stage is active.
    [[nodiscard]] bool recording_stage() const;
    // Ends the recording stage and returns this machine's team input; the
    // real match, land, view and sound are still at the round's start.
    [[nodiscard]] std::expected<RoundInput, std::string> finish_recording_stage();

    // Whether a round's play-out runs: every team's recorded frames played
    // on the real match, which its world and sound follow. advance() drives
    // it. Once the frames run out (and physics settles under Settle) it turns
    // false while the match stays alive for another round. A round with a
    // decided outcome plays through its ending.
    [[nodiscard]] bool playing_out() const;

    // Whether this machine plays the match, rather than a recording.
    [[nodiscard]] bool live() const;
    // Whether it plays a round of an online match (start_online).
    [[nodiscard]] bool online() const;
    // Whether this machine hosts the online match (start_online).
    [[nodiscard]] bool online_host() const;
    // The team this machine records (sim::round_team, 1..6): its player's
    // first team in play. 0 for a spectator, a player with no team in play, and
    // in an Immediate round that places another player's worm.
    [[nodiscard]] std::int32_t online_local_team() const;
    // Number of held-action frames recorded in the active recording stage.
    [[nodiscard]] std::size_t recording_stage_frames() const;
    // Whether the recording is to be committed as it is: the team's turn is
    // over (Immediate), its longest length is reached, or the host closes the
    // round.
    [[nodiscard]] bool recording_done() const;
    // Whether only the host's closing of the round ends the recording, with the
    // turn not over yet.
    [[nodiscard]] bool recording_closed_early() const;
    // What the recording has left, in ms: of the team's turn or retreat under
    // Immediate, whose clock is the private match's, and of its frames under
    // Settle. None without a recording, and before its turn has started.
    [[nodiscard]] std::optional<std::uint64_t> recording_left_ms() const;
    // Whether the match uses WORMHEAD's online simultaneous commit-reveal rounds.
    [[nodiscard]] bool simultaneous() const;
    [[nodiscard]] std::uint32_t round_number() const;
    [[nodiscard]] std::uint16_t max_round_frames() const;
    [[nodiscard]] bool online_round_submitted() const;
    [[nodiscard]] protocol::session::RoundPhase online_round_phase() const;
    // Commits `input` as this machine's part in the round, and tells how many of
    // its frames the others get: all, unless they are too many bytes to send.
    [[nodiscard]] std::expected<std::size_t, std::string> submit_online_round(const RoundInput& input);
    [[nodiscard]] std::expected<std::size_t, std::string> submit_online_round(
        const RoundInput& input, const protocol::session::RoundNonce& nonce);
    [[nodiscard]] const std::vector<protocol::session::RoundFault>& last_round_faults() const;
    // The round number that last_round_faults() belongs to, or none before
    // the first simultaneous play-out starts.
    [[nodiscard]] std::optional<std::uint32_t> last_round_faults_round() const;
    // Whether that round went on without the turn of this machine's player, who
    // had one: it was not sent in time.
    [[nodiscard]] bool last_round_left_out() const;
    // The peers whose match was not this machine's as they recorded the last
    // round played out: the two have parted, and play on differently.
    [[nodiscard]] const std::vector<std::uint8_t>& parted_peers() const;
    // True while a simultaneous online match waits on other peers' commits or
    // reveals before the play-out.
    [[nodiscard]] bool waiting_for_others() const;
    // The peer faults reported for the most recently started play-out round,
    // at most once per round; empty before the first play-out, when a round
    // has no faults, or on repeated calls for the same round.
    [[nodiscard]] std::vector<protocol::session::RoundFault> take_new_round_faults();
    // What became of the player's turn when the others don't see all of it or
    // it ended before its time, once for each such turn.
    [[nodiscard]] std::optional<LostTurn> take_lost_turn();
    // The peers whose match has parted from this machine's (parted_peers),
    // once in a match: from then on it differs in every round.
    [[nodiscard]] std::vector<std::uint8_t> take_parted_peers();
    // The UTF-8 display name of online participant `peer`, or empty if absent.
    [[nodiscard]] std::string online_peer_name(std::uint8_t peer) const;
    // Whether this machine's chat line is open: the text typed goes into it.
    [[nodiscard]] bool typing() const;

    // An online round's end: its session goes, which puts the round's links
    // back on the lobby's channel, and the match plays no more. A round
    // that hasn't ended (end()) is UNFINISHED. The host's next round on a
    // library map picks its seed from `random`, the machine's random bits.
    // None for a match that isn't online, and after the first call.
    [[nodiscard]] std::optional<OnlineRoundEnd> finish_online(std::uint32_t random);

    // An offline round's end, as WA's offline screen takes it after the match:
    // the round counted (sim::setup::count_round), and where the match goes. A
    // round that hasn't ended (end()) is QUIT. The next round on a library map
    // picks its seed from `random`, the machine's random bits. None for a
    // recording, an online round, and after the first call.
    [[nodiscard]] std::optional<OfflineRoundEnd> finish_offline(std::uint32_t random);

    // Which of the Escape menu's pictures (WA's pause menu: Escape, a
    // gamepad's START) takes the pointer. Offline the match waits while one
    // does; over a network it plays on.
    [[nodiscard]] EscapeMenuShown escape_menu() const;
    // Whether the menu's Minimise was picked since the last take: the app
    // minimises the window.
    [[nodiscard]] bool take_minimise();
    // The volume the menu's slider set since the last take, as the app's
    // game volume (0 to sound::FULL_VOLUME); the match already hears it.
    [[nodiscard]] std::optional<std::int32_t> take_volume();

    // The sim's steps the engine has taken.
    [[nodiscard]] std::size_t steps() const;

    // A match this machine plays, offline or a round of an online match, is
    // saved as WA saves the round's recording: a .WAgame in the game's
    // User\Games named for when it started and who played (recording_name),
    // holding the commands played until now and the round's end, as the
    // engine's release ends them: for a match being left. Its names, or
    // why not. Once: after that, and for a recording played, nothing is
    // saved.
    [[nodiscard]] std::expected<std::optional<SavedRecording>, std::string> save_recording();

    // The checksum WA takes of the sim's state at its sync points, of the
    // state now: the machines of an online round have the same one after the
    // same steps.
    [[nodiscard]] std::uint32_t checksum() const;

    // What the match is heard with, from the game's files: the app's sound
    // plays it, at the volume it sets. None once the match has ended, its
    // sounds stopped, or when they didn't load.
    [[nodiscard]] std::shared_ptr<sound::MatchSound> sound() const;

private:
    friend struct test::MatchAccess;

    // WORMHEAD's line as the frames show it.
    [[nodiscard]] const std::string& wormhead_phase() const;

    explicit Match(std::unique_ptr<MatchPlay> playing);

    // Plays `inputs` on a match that no session feeds, from its round-start
    // state, merging every team's held actions frame by frame. `round` picks
    // which team starts each frame's order, rotating from one round to the
    // next. An online match is handed its round by its session instead, and
    // starts the same play-out with it. The app plays simultaneous turns
    // online only, so this is for the tests of a play-out that need no
    // second machine.
    [[nodiscard]] std::expected<void, std::string> play_out(const RoundInputs& inputs, std::size_t round = 0);
    // Every listed team's recorded frames have been supplied to its controls,
    // including after the round's play-out finishes.
    [[nodiscard]] bool play_out_done() const;

    // advance() without the rounds driven around the frame: for the tests that
    // start, finish and submit a round's recording themselves.
    void advance_frame(std::uint64_t now_ms, controls::Devices& devices);

    // R while a recording plays alone: it plays again from its start, loaded
    // again, at the speed set, drawn as it was.
    void restart();

    // A match Match setup chose: its first round, or the round after
    // `before`.
    [[nodiscard]] static std::expected<Match, std::string> start_local(
        const LocalChoices& choices, const PlayedRound* before, std::int32_t rounds_before,
        const std::filesystem::path& game_folder, const assets::BuiltinSchemes& builtins,
        const controls::BindingSet& bindings, const MatchLoadSteps& steps);

    // The match as it plays, with its engine and the recording it plays, which
    // are large: on the heap.
    std::unique_ptr<MatchPlay> playing_;
    bool keeps_colour_ = false;
};

}  // namespace wh::game

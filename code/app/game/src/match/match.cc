// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/game/match/match.hh>

#include <match/chat_host.hh>
#include <match/engine_timing.hh>
#include <match/escape_menu.hh>
#include <match/frame_slew.hh>
#include <match/live_keys.hh>
#include <match/match_play.hh>
#include <match/match_sound_load.hh>
#include <match/sound_hooks.hh>
#include <resources/match_resources.hh>
#include <rounds/online_play.hh>
#include <rounds/recording_stage.hh>
#include <rounds/round_codec.hh>
#include <rounds/round_log.hh>
#include <rounds/round_playback.hh>
#include <rounds/team_controls.hh>
#include <world/match_world.hh>

#include <wh/assets/game_files/builtin_schemes.hh>
#include <wh/assets/landgen/land_builder.hh>
#include <wh/assets/maps/map.hh>
#include <wh/assets/text/language.hh>
#include <wh/audio/classic/classic_director.hh>
#include <wh/audio/director/listener.hh>
#include <wh/controls/actions/action.hh>
#include <wh/controls/actions/action_reader.hh>
#include <wh/controls/actions/binding_set.hh>
#include <wh/controls/actions/edge_model.hh>
#include <wh/controls/commands/match_input.hh>
#include <wh/controls/devices/devices.hh>
#include <wh/controls/devices/pointer.hh>
#include <wh/controls/engine/chat_line.hh>
#include <wh/controls/engine/chat_setup.hh>
#include <wh/controls/engine/local_action.hh>
#include <wh/controls/events/control.hh>
#include <wh/filesystem/game_folder.hh>
#include <wh/game/maps/match_map.hh>
#include <wh/game/match/frame_clock.hh>
#include <wh/game/replays/replay_facts.hh>
#include <wh/game/world/draw_backend.hh>
#include <wh/match_engine/engine.hh>
#include <wh/match_engine/engine_options.hh>
#include <wh/match_engine/load_progress.hh>
#include <wh/match_engine/replay_checks.hh>
#include <wh/match_engine/replay_steps.hh>
#include <wh/match_engine/round_end.hh>
#include <wh/match_engine/step_feed.hh>
#include <wh/match_setup/live_request.hh>
#include <wh/match_setup/match_setup.hh>
#include <wh/match_setup/replay_map.hh>
#include <wh/match_setup/replay_request.hh>
#include <wh/math/fixed.hh>
#include <wh/protocol/wagame.hh>
#include <wh/protocol/wagame_header.hh>
#include <wh/renderer/match_view/hud/chat_history.hh>
#include <wh/renderer/match_view/hud/pause_menu.hh>
#include <wh/renderer/match_view/teams/teams_seen.hh>
#include <wh/sdl/clock.hh>
#include <wh/sdl/random.hh>
#include <wh/sim/checksum/match_checksum.hh>
#include <wh/sim/command.hh>
#include <wh/sim/events/match_event.hh>
#include <wh/sim/events/sound.hh>
#include <wh/sim/match.hh>
#include <wh/sim/match/placement.hh>
#include <wh/sim/match/round_results.hh>
#include <wh/sim/match_observer.hh>
#include <wh/sim/setup/match_request.hh>
#include <wh/sim/setup/next_round.hh>
#include <wh/sim/setup/pre_match.hh>
#include <wh/sim/setup/setup_blocker.hh>
#include <wh/sim/state/local_input.hh>
#include <wh/sim/state/match_state.hh>
#include <wh/sim/state/round_gate.hh>
#include <wh/sim/state/settings_block.hh>
#include <wh/sim/state/simultaneous_turns.hh>
#include <wh/sound/match_sound.hh>
#include <wh/sound/volume.hh>
#include <wh/utils/windows_1252.hh>

#include <spdlog/spdlog.h>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <filesystem>
#include <format>
#include <fstream>
#include <ios>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

namespace wh::game {

namespace {

namespace wagame = protocol::wagame;

constexpr char FIRST_PRINTABLE = ' ';
constexpr char LAST_PRINTABLE = '~';

std::optional<std::vector<std::uint8_t>> read_bytes(const std::filesystem::path& file) {
    std::ifstream stream(file, std::ios::binary);
    if (!stream) {
        return std::nullopt;
    }

    const std::string text(std::istreambuf_iterator<char>(stream), std::istreambuf_iterator<char>{});
    std::vector<std::uint8_t> bytes(text.size());
    std::ranges::transform(text, bytes.begin(), [](char unit) { return static_cast<std::uint8_t>(unit); });
    return bytes;
}

// The log's text for WA's bytes: up to the first NUL, with a '?' for each
// byte outside printable ASCII.
std::string printable(std::span<const std::uint8_t> bytes) {
    std::string text;
    for (const std::uint8_t byte : bytes) {
        const auto unit = static_cast<char>(byte);
        if (unit == '\0') {
            break;
        }

        text.push_back(unit >= FIRST_PRINTABLE && unit <= LAST_PRINTABLE ? unit : '?');
    }

    return text;
}

std::span<const std::uint8_t> name_bytes(const wagame::RawName& name) { return name; }

template <std::size_t MAX>
std::span<const std::uint8_t> name_bytes(const wagame::CountedString<MAX>& name) {
    return name.bytes;
}

// The sound of the match `request` set up with `settings`, from the game's
// files in `folder`, its loading told to `steps`: the total of the steps
// WA.exe's loading screen counts first, the sound once it is loaded.
std::shared_ptr<sound::MatchSound> sound_loaded(const sim::setup::MatchRequest& request,
                                                const sim::SettingsBlock& settings,
                                                const filesystem::GameFolder& folder, const MatchLoadSteps& steps) {
    if (steps.set_up) {
        steps.set_up(match_engine::LoadProgress::total_steps(true, settings.team_count));
    }

    auto sound = load_match_sound(request, folder, steps.step);
    if (sound && steps.heard) {
        steps.heard(sound);
    }

    return sound;
}

std::string team_names(const wagame::Header& header) {
    std::string names;
    for (const auto& team : header.teams) {
        if (!team) {
            continue;
        }

        if (!names.empty()) {
            names += ", ";
        }

        names += std::visit([](const auto& name) { return printable(name_bytes(name)); }, team->name);
    }

    return names;
}

// The maps a replay's land is built from: a theme file's, one by name, or a
// seeded one.
std::string map_text(const sim::setup::MatchRequest::MapRequest& map) {
    if (sim::theme_file(map.descriptor_kind)) {
        return "a theme file's map";
    }

    if (map.descriptor_kind == sim::MapKind::NAMED) {
        return std::format("the map {}", printable(map.name));
    }

    return std::format("a map seeded with {}", map.seed);
}

// The player's words for a set-up that stopped on its WORMHEAD rules, which
// say more than a generic failure; the log keeps the stop's own detail.
std::string setup_failure_text(const sim::setup::SetupStop& stop, std::string_view fallback) {
    switch (stop.blocker) {
    case sim::setup::SetupBlocker::UNREADABLE_RULES:
        return "the WORMHEAD rules don't read";
    case sim::setup::SetupBlocker::UNPLAYABLE_RULES:
        return "WORMHEAD doesn't play these rules yet";
    default:
        return std::string(fallback);
    }
}

// WA's offline screen's choices for the match (LiveChoices): a map of the map
// library by name, with the seed picked for it as the rolling seed; else a map
// file, as data\current.thm holds it. A seeded or generated map goes as a
// generated map's file.
match_setup::LiveChoices live_choices(const LocalChoices& local) {
    match_setup::LiveChoices choices;
    std::ranges::copy(local.scheme.bytes(), choices.scheme.begin());
    choices.builtin_scheme = static_cast<std::int8_t>(local.scheme.builtin());
    choices.teams.assign(local.teams.teams().begin(), local.teams.teams().end());
    choices.rolling_seed = local.rolling_seed;
    choices.wormhead_rules = local.wormhead_rules;
    if (const auto* library = std::get_if<LibraryMap>(&local.map)) {
        choices.named_map = library->name;
        choices.rolling_seed = library->seed;
    } else if (const auto* file = std::get_if<MapFile>(&local.map)) {
        choices.map_thm = file->thm;
    } else {
        choices.map_thm = assets::write_generated_thm(map_header(local.map).value());
    }

    return choices;
}

// The map block WA.exe writes first in a round's recording: a map of WA's list
// by its name and seed, else `thm`, the map's data\current.thm as it is.
std::vector<std::uint8_t> map_block(const sim::setup::MatchRequest::MapRequest& map, std::vector<std::uint8_t>&& thm) {
    return map.descriptor_kind == sim::MapKind{} ? std::move(thm) : match_setup::recorded_map_block(map);
}

// The match's map, for the log.
std::string local_map_text(const MatchMapSource& map) {
    if (const auto* library = std::get_if<LibraryMap>(&map)) {
        return std::format("the library's map {} seeded with {}", library->name, library->seed);
    }

    if (std::holds_alternative<MapFile>(map)) {
        return "a map file";
    }

    return std::format("the map seeded with {}", map_header(map).value().seed);
}

// The input of the steps nobody plays: who is there, and no commands.
class NobodyPlays final : public match_engine::LiveInput {
public:
    explicit NobodyPlays(const sim::SessionPeers& peers) : peers_(peers) {}

    std::vector<sim::Command> produce(const sim::MatchState& /*match*/) override { return {}; }

    sim::LocalInput keys(const sim::MatchState& /*match*/) override {
        sim::LocalInput input;
        input.peers = peers_;
        return input;
    }

    [[nodiscard]] sim::SessionPeers peers() const override { return peers_; }

private:
    sim::SessionPeers peers_;
};

}  // namespace

std::expected<Match, std::string> Match::load(const std::filesystem::path& file,
                                              const std::filesystem::path& game_folder,
                                              const assets::BuiltinSchemes& builtins,
                                              const controls::BindingSet& bindings, const MatchLoadSteps& steps) {
    const auto bytes = read_bytes(file);
    if (!bytes) {
        return std::unexpected("the file doesn't open");
    }

    const auto parsed = wagame::parse(*bytes);
    if (!parsed) {
        return std::unexpected(
            std::format("not a .WAgame file (WA's error {})", wagame::original_result(parsed.error())));
    }

    const auto header = wagame::parse_header(parsed->header, parsed->container_format);
    if (!header) {
        return std::unexpected(
            std::format("its header doesn't read (WA's error {})", wagame::original_result(header.error())));
    }

    if (too_old(header->prefix.logic_version)) {
        return std::unexpected(std::format("it's from an older WA (logic version {}), which isn't supported",
                                           header->prefix.logic_version));
    }

    auto request = match_setup::request_from_header(*header, {}, builtins);
    if (!request) {
        return std::unexpected(std::format("its match can't be played: {}", request.error().detail));
    }

    const auto map = match_setup::map_request(parsed->map_descriptor);
    if (!map) {
        return std::unexpected(std::format("its map can't be played: {}", map.error().detail));
    }

    request->map = *map;
    const auto source = match_setup::land_source(parsed->map_descriptor);
    if (!source) {
        return std::unexpected(std::format("its map can't be played: {}", source.error().detail));
    }

    auto set_up =
        match_setup::set_up_match(*request, *source, filesystem::GameFolder(game_folder), match_setup::GfxArchive::GFX);
    if (!set_up) {
        return std::unexpected(std::format("its match doesn't set up: {}", set_up.error().detail));
    }

    auto commands = wagame::decode_body(parsed->body, wagame::replay_stream(parsed->container_format, header->prefix));
    if (!commands) {
        return std::unexpected(std::format("its commands don't decode from byte {}", commands.error().offset));
    }

    spdlog::info("a match of logic version {} is loaded: teams {}; {}", request->logic_version, team_names(*header),
                 map_text(request->map));
    auto heard_with = sound_loaded(*request, set_up->built->settings, filesystem::GameFolder(game_folder), steps);
    auto start = std::make_unique<const sim::MatchState>(set_up->built->state);
    const bool engine_frames = wagame::engine_runs_frames(parsed->container_format, header->prefix);
    auto playing = std::make_unique<MatchPlay>(
        std::move(*commands), std::move(set_up->built->state), set_up->built->settings, set_up->start_checksum,
        engine_frames, game_folder, std::move(set_up->land_dat), std::move(heard_with), bindings);
    playing->start = std::move(start);
    return Match(std::move(playing));
}

std::expected<Match, std::string> Match::start(const LocalChoices& choices, const std::filesystem::path& game_folder,
                                               const assets::BuiltinSchemes& builtins,
                                               const controls::BindingSet& bindings, const MatchLoadSteps& steps) {
    return start_local(choices, nullptr, 0, game_folder, builtins, bindings, steps);
}

std::expected<Match, std::string> Match::start_next(const LocalChoices& choices, const PlayedRound& before,
                                                    std::int32_t rounds_before,
                                                    const std::filesystem::path& game_folder,
                                                    const assets::BuiltinSchemes& builtins,
                                                    const controls::BindingSet& bindings, const MatchLoadSteps& steps) {
    return start_local(choices, &before, rounds_before, game_folder, builtins, bindings, steps);
}

LocalChoices next_round_choices(const LocalChoices& played, std::uint32_t rolling_seed) {
    LocalChoices next = played;
    next.rolling_seed = rolling_seed;
    if (auto* library = std::get_if<LibraryMap>(&next.map)) {
        library->seed = rolling_seed;
    }

    return next;
}

std::expected<Match, std::string> Match::start_local(const LocalChoices& choices, const PlayedRound* before,
                                                     std::int32_t rounds_before,
                                                     const std::filesystem::path& game_folder,
                                                     const assets::BuiltinSchemes& builtins,
                                                     const controls::BindingSet& bindings,
                                                     const MatchLoadSteps& steps) {
    // The words are the player's; the set-up's detail, which names where it
    // stopped, is the log's.
    match_setup::LiveChoices live = live_choices(choices);
    auto request = match_setup::live_request(live, builtins);
    if (!request) {
        spdlog::warn("the match isn't set up: {}", request.error().detail);
        return std::unexpected(
            setup_failure_text(request.error(), "WORMHEAD doesn't play a match set up like this yet"));
    }

    if (before != nullptr) {
        // The round after `before`, on the map and seeds the screen holds now.
        sim::setup::MatchRequest next =
            sim::setup::next_round_request(before->counted, before->launched, before->results);
        next.map = request->request.map;
        next.rolling_seed = request->request.rolling_seed;
        next.logic_version = request->request.logic_version;
        if (request->request.wormhead_rules) {
            next.wormhead_rules = request->request.wormhead_rules;
        }

        request->request = std::move(next);
    }

    match_setup::SetupTrace trace;
    auto set_up = match_setup::set_up_match(request->request, request->land, filesystem::GameFolder(game_folder),
                                            match_setup::GfxArchive::GFX, &trace);
    if (!set_up) {
        spdlog::warn("the match doesn't set up: {}", set_up.error().detail);
        return std::unexpected(setup_failure_text(set_up.error(), "the game's files don't set it up"));
    }

    spdlog::info("{} of {} teams starts on {}, scheme {}",
                 before == nullptr ? std::string("a match") : std::format("round {}", rounds_before + 1),
                 choices.teams.teams().size(), local_map_text(choices.map), choices.scheme.name());
    auto heard_with =
        sound_loaded(request->request, set_up->built->settings, filesystem::GameFolder(game_folder), steps);
    // WAgame headers cannot store the Immediate turn-end rule.
    std::optional<RoundLog> log;
    if (!sim::immediate_turn_end(set_up->built->state)) {
        log.emplace(RoundLog::Round{.request = request->request,
                                    .map_block = map_block(request->request.map, std::move(live.map_thm)),
                                    .started = sdl::utc_seconds().value_or(0),
                                    .kind = RecordingKind::OFFLINE,
                                    .before = rounds_before});
    }

    auto playing = std::make_unique<MatchPlay>(std::move(set_up->built->state), set_up->built->settings,
                                               set_up->start_checksum, game_folder, std::move(set_up->land_dat),
                                               std::move(heard_with), bindings, std::move(log));
    playing->offline.emplace(MatchPlay::OfflineRound{
        .request = std::move(request->request), .launched = std::move(trace.launched), .named_map = live.named_map});
    return Match(std::move(playing));
}

std::expected<Match, std::string> Match::start_online(const OnlineRound& round,
                                                      const std::filesystem::path& game_folder,
                                                      const assets::BuiltinSchemes& builtins,
                                                      const controls::BindingSet& bindings) {
    auto launch = online_launch(round, builtins);
    if (!launch && launch.error().blocker == sim::setup::SetupBlocker::COMPUTER_TEAM) {
        return std::unexpected("computer teams don't play online yet");
    }

    if (!launch) {
        spdlog::warn("the round isn't set up: {}", launch.error().detail);
        return std::unexpected(
            setup_failure_text(launch.error(), "WORMHEAD doesn't play a round set up like this yet"));
    }

    const filesystem::GameFolder folder(game_folder);
    match_setup::SetupTrace trace;
    auto set_up = set_up_online(*launch, folder, trace);
    if (!set_up) {
        spdlog::warn("the round doesn't set up: {}", set_up.error().detail);
        return std::unexpected(setup_failure_text(set_up.error(), "the game's files don't set the round up"));
    }

    auto session = round_session(set_up->built->state.settings, round.links);
    if (!session) {
        spdlog::warn("{}", session.error());
        return std::unexpected("the round's connections don't make a session");
    }

    const auto* named = std::get_if<assets::NamedMap>(&launch->live.land);
    auto play = std::make_unique<OnlinePlay>(std::move(*session), launch->live.request, std::move(trace.launched),
                                             named ? std::optional(named->name) : std::nullopt);
    if (sim::simultaneous_active(set_up->built->state)) {
        // Draw and Sudden Death act locally without a network command source;
        // simultaneous online rounds only offer Quit and resume in Escape.
        set_up->built->settings.menu_without_draw = 1;
        set_up->built->settings.menu_without_sudden_death = 1;
        set_up->built->state.settings.menu_without_draw = true;
        set_up->built->state.settings.menu_without_sudden_death = true;
        play->enable_rounds(set_up->built->state, controls::ACTION_COUNT);
    }
    spdlog::info("{} of an online match starts, for player {} of {}",
                 round.before ? "a later round" : "the first round", round.choices.local_slot,
                 set_up->built->state.settings.participant_count);
    // WAgame headers cannot store Simultaneous turns or the Immediate turn-end rule.
    std::optional<RoundLog> log;
    if (!play->simultaneous() && !sim::immediate_turn_end(set_up->built->state)) {
        log.emplace(
            RoundLog::Round{.request = launch->live.request,
                            .map_block = map_block(launch->live.request.map, std::vector(round.choices.map_thm)),
                            .started = sdl::utc_seconds().value_or(0),
                            .kind = RecordingKind::ONLINE,
                            .before = round.rounds_before});
    }
    auto playing = std::make_unique<MatchPlay>(std::move(set_up->built->state), set_up->built->settings,
                                               set_up->start_checksum, game_folder, std::move(set_up->land_dat),
                                               nullptr, bindings, std::move(log), std::move(play));
    if (playing->online && playing->online->simultaneous()) {
        const std::size_t peers = std::min<std::size_t>(playing->online->session().peers(), sim::SessionPeers::SLOTS);
        for (std::size_t peer = 0; peer < peers; ++peer) {
            playing->online_peers.present.at(peer) = true;
            playing->online_peers.playing.at(peer) = true;
        }
    }
    playing->unheard = launch->live.request;
    return Match(std::move(playing));
}

Match::Match(std::unique_ptr<MatchPlay> playing) : playing_(std::move(playing)) {}

void Match::restart() {
    MatchPlay& old = *playing_;
    // The HUD's text objects go with the old manager and are made again. A
    // fresh set draws as the old one would: the board's line, the one faded
    // text, starts its picture over with each line, and the others redraw
    // whenever what they show changes. The old objects' pictures go with
    // them, rather than outliving them.
    if (old.resources) {
        if (const auto remade = old.resources->start_over(); !remade) {
            spdlog::warn("the recording doesn't play again: {}", remade.error());
            return;
        }
    }

    // The restart rebuilds the match from the start state kept since it was
    // loaded, and the sounds stop as the old objects go and as the sound is
    // stopped whole; the music plays on. It keeps the speed and the step state,
    // the mark, the skip, what is left of a frame, and the screen's modes but
    // the energy bars, which go back to the option. The camera starts over,
    // unless this machine looked around freely.
    if (old.sound) {
        old.sound->reload();
        old.sound->end_replay_slowdown();
    }

    auto state = std::make_unique<sim::MatchState>(*old.start);
    auto next = std::make_unique<MatchPlay>(std::vector(old.commands), std::move(*state), old.settings,
                                            old.start_checksum, old.engine_frames, old.folder.root(),
                                            std::vector<std::uint8_t>{}, std::move(old.sound), old.bindings_kept);
    next->start = std::move(old.start);
    next->backend = old.backend;
    // The keys go on being read as they were, so a held R is not pressed
    // again.
    next->watching = std::move(old.watching);
    next->clock = old.clock;
    next->timing = old.timing;
    next->mark = old.mark;
    next->skipping = old.skipping;
    next->restart_camera = old.restart_camera;
    // A match not shown yet keeps its land for when it is.
    next->land_dat = std::move(old.land_dat);
    if (old.world && old.shown) {
        MatchLook look = old.world->look();
        look.energy_bars = old.shown->look.energy_bars;
        if (old.world->free_look()) {
            next->restart_camera = old.world->kept_camera();
        }

        next->resources = std::move(old.resources);
        next->show_world(old.shown->width, old.shown->height, look);
        if (old.sizes) {
            next->world->resize(*old.sizes);
            next->sizes = old.sizes;
        }

        next->world->keep_tags_of(*old.world);
        next->world->set_free_look(old.world->free_look());
        if (next->restart_camera) {
            next->world->place_camera(*next->restart_camera);
        }
    }

    spdlog::info("the recording plays again from its start{}",
                 next->mark != 0 ? std::format(", fast to frame {}", next->mark) : std::string());
    playing_ = std::move(next);
}

Match::Match(Match&&) noexcept = default;

Match& Match::operator=(Match&&) noexcept = default;

Match::~Match() = default;

std::int32_t Match::load_total() const {
    return match_engine::LoadProgress::total_steps(true, playing_->settings.team_count);
}

std::expected<void, std::string> Match::load_sound(const MatchLoadSteps& steps) {
    MatchPlay& playing = *playing_;
    if (!playing.unheard || playing.resources || playing.world) {
        return std::unexpected("a match's sound is loaded once, before its art");
    }

    playing.sound = sound_loaded(*playing.unheard, playing.settings, playing.folder, steps);
    playing.heard.sound = playing.sound.get();
    playing.unheard.reset();
    return {};
}

Match::LoadingPeers Match::loading_peers() {
    OnlinePlay* const play = playing_->online.get();
    if (play == nullptr) {
        return {};
    }

    return [play](std::int32_t percent, std::uint64_t now_ms) { play->tell_loading(percent, now_ms); };
}

std::expected<void, std::string> Match::load_art(std::int32_t width, const assets::LoadStep& step) {
    MatchPlay& playing = *playing_;
    if (playing.resources || playing.world || playing.steps != 0) {
        return std::unexpected("a match's art is loaded once, before it is shown");
    }

    auto resources = MatchResources::load(playing.folder, assets::BASE_LANGUAGE, std::move(playing.land_dat),
                                          playing.settings, width, step);
    if (!resources) {
        return std::unexpected(std::move(resources.error()));
    }

    playing.resources = std::move(*resources);
    return {};
}

std::expected<void, std::string> Match::show(std::int32_t width, std::int32_t height, const MatchLook& look) {
    MatchPlay& playing = *playing_;
    if (playing.world || playing.steps != 0) {
        return std::unexpected("a match is shown once, before its first step");
    }

    if (playing.unheard) {
        if (auto heard = load_sound(); !heard) {
            return heard;
        }
    }

    if (!playing.resources) {
        if (auto loaded = load_art(width); !loaded) {
            return loaded;
        }
    }

    playing.show_world(width, height, look);
    // The music's playlist, drawn as WA's front end draws it.
    if (playing.sound) {
        playing.sound->start_music(sound::music_playlist([] { return sdl::random_bits(); }));
    }

    if (simultaneous() && playing.gated()) {
        // The match goes on to its first round's gate before anybody records.
        const sim::MatchState& state = playing.engine.match();
        NobodyPlays nobody(playing.online_peers);
        while (!sim::round_waiting(state)) {
            const sim::RoundEndQuery round_end = sim::round_end_query(state);
            if (round_end.decided || round_end.seen_over ||
                playing.engine.phase() != match_engine::EnginePhase::PLAYING) {
                break;
            }

            const std::size_t steps = playing.engine.frame(nobody);
            playing.steps += steps;
            if (playing.stops_unported() || steps == 0) {
                break;
            }
        }

        playing.engine.set_live_input(playing.keys.get());
    }

    return {};
}

void Match::resize(const PictureSizes& sizes) {
    if (playing_->world) {
        playing_->world->resize(sizes);
        playing_->sizes = sizes;
    }

    if (playing_->stage) {
        playing_->stage->world().resize(sizes);
    }

    // The typed line follows the HUD's width.
    if (playing_->chat_host) {
        playing_->chat_host->refit(sizes.hud.value_or(sizes.world).width);
        playing_->keys->input.chat_line_resized();
    }
}

void Match::forget() {
    if (playing_->world) {
        playing_->world->forget();
    }

    if (playing_->stage) {
        playing_->stage->world().forget();
    }
}

void Match::skip_fade_in() {
    if (playing_->stage) {
        playing_->stage->world().skip_fade_in();
    } else if (playing_->world) {
        playing_->world->skip_fade_in();
    }
}

void Match::pan_camera(std::int32_t dx, std::int32_t dy) {
    if (playing_->stage) {
        playing_->stage->world().pan_camera(dx, dy);
    } else if (playing_->world) {
        playing_->world->pan_camera(dx, dy);
    }
}

void Match::set_backend(DrawBackend backend) {
    playing_->backend = backend;
    if (playing_->world) {
        playing_->world->set_backend(backend);
    }

    if (playing_->stage) {
        playing_->stage->world().set_backend(backend);
    }
}

DrawBackend Match::backend() const { return playing_->backend; }

std::optional<MatchLook> Match::look() const {
    if (!playing_->world) {
        return std::nullopt;
    }

    return playing_->world->look();
}

void Match::advance(std::uint64_t now_ms, controls::Devices& devices) {
    MatchPlay& playing = *playing_;
    // A finished online round plays no more: its engine's session is gone.
    if (playing.online && playing.online->finished()) {
        return;
    }

    // The session's ticks go on whatever the window does, as the network's
    // own timer does.
    if (playing.online) {
        playing.online->service(now_ms);
        if (!playing.end && playing.online->simultaneous()) {
            if (playing.online->round_phase() == protocol::session::RoundPhase::HOST_LOST) {
                if (playing.stage) {
                    if (const auto discarded = finish_recording_stage(); !discarded) {
                        spdlog::warn("could not end the recording stage after losing the host: {}", discarded.error());
                    }
                }

                playing.end_play_out();
                playing.close_escape_menu();
                playing.end = MatchEnd::HOST_LOST;
                playing.follow_end();
                spdlog::info("the host was lost during a simultaneous round at step {}", playing.steps);
                return;
            }

            if (playing.stage) {
                if (const auto completed = playing.online->take_completed_round()) {
                    if (const auto discarded = finish_recording_stage(); !discarded) {
                        spdlog::warn("could not end the recording stage for completed round: {}", discarded.error());
                    }

                    playing.start_online_play_out(*completed);
                    return;
                }
            }
        }
    }

    if (playing.stage) {
        playing.advance_stage(now_ms, devices);
        return;
    }

    if (playing.playback) {
        playing.advance_play_out(now_ms, devices);
        return;
    }

    if (playing.online && playing.online->simultaneous()) {
        playing.now_ms = now_ms;
        // After a local Quit while waiting, step the fade frames to STOPPED so
        // the match ends cleanly instead of freezing in FADING.
        if (playing.engine.phase() == match_engine::EnginePhase::FADING) {
            const std::size_t frames = playing.clock.advance(now_ms);
            if (!playing.minimized) {
                playing.tick_display(frames);
                const std::size_t taken = playing.run_frames([&playing, &devices] {
                    playing.keys->devices = &devices;
                    static_cast<void>(playing.engine.frame(*playing.keys));
                    playing.keys->devices = nullptr;
                    if (playing.engine.phase() == match_engine::EnginePhase::STOPPED) {
                        if (playing.online->session().host() && playing.online->has_pending_round_delivery()) {
                            playing.online->begin_final_drain();
                        } else {
                            playing.end = MatchEnd::ROUND_ENDED;
                            spdlog::info("the round ended while waiting at step {}", playing.steps);
                        }
                    }
                });
                playing.engine.display_frame(static_cast<std::int32_t>(taken));
                playing.follow_end();
            }

            return;
        }

        if (!playing.end && playing.engine.phase() == match_engine::EnginePhase::STOPPED) {
            if (!playing.online->final_drain_active()) {
                playing.end = MatchEnd::ROUND_ENDED;
                playing.follow_end();
                spdlog::info("the final online round drain completed at step {}", playing.steps);
            }

            return;
        }

        if (!playing.end) {
            if (const auto completed = playing.online->take_completed_round()) {
                playing.start_online_play_out(*completed);
                return;
            }
        }

        const std::size_t frames = playing.clock.advance(now_ms);
        if (playing.minimized) {
            return;
        }

        if (!playing.end) {
            playing.follow_escape_menu(devices);
        }

        playing.tick_display(frames);
        playing.follow_end();
        return;
    }

    const std::size_t frames = playing.clock.advance(now_ms);
    playing.now_ms = now_ms;

    if (!playing.keys) {
        // The keys, the display's ticks, then the steps, as WA.exe's frame
        // goes.
        if (!playing.end) {
            playing.read_playback_keys(devices);
        }

        if (std::exchange(playing.restart_asked, false)) {
            restart();
        }

        MatchPlay& played = *playing_;
        played.tick_display(frames);
        played.playback_frames();
        played.follow_end();
        return;
    }

    // While its window is minimized WA's frame has no engine frame due and runs
    // no tick of the display: the match waits, its round's end too. The clock
    // runs on, so nothing is caught up once it's shown.
    if (playing.minimized) {
        return;
    }

    // The frame's keys, the display's ticks, then the engine frames due,
    // as WA.exe's frame goes.
    if (!playing.end) {
        playing.read_keys(devices);
    }

    playing.tick_display(frames);
    const std::size_t taken = playing.run_frames([&playing, &devices] { playing.live_frame(devices); });

    playing.engine.display_frame(static_cast<std::int32_t>(taken));
    playing.show_chat_lines();
    // What the frame's keys and steps did to the weapon panel, followed as the
    // frame is drawn: a minimized frame, which draws nothing, follows none.
    if (playing.world) {
        controls::MatchInput& input = playing.keys->input;
        playing.world->follow_panel(playing.engine.match(), input.panel(), input.focus().pointer);
    }

    playing.follow_end();
}

// The match's display suspended and back, from the window's WM_SIZE.
void Match::set_minimized(bool minimized, controls::Devices& devices) {
    MatchPlay& playing = *playing_;
    if (!playing.keys || minimized == playing.minimized) {
        return;
    }

    playing.minimized = minimized;
    playing.engine.suspend_display(minimized);
    if (minimized) {
        devices.suspend_display();
    } else {
        devices.resume_display();
    }
}

bool Match::minimized() const { return playing_->minimized; }

void Match::show_wormhead_phase(std::string&& text) {
    playing_->wormhead_phase = simultaneous() ? std::move(text) : std::string();
}

const std::string& Match::wormhead_phase() const { return playing_->wormhead_phase; }

MatchFrame Match::frame() {
    MatchPlay& playing = *playing_;
    if (!playing.world) {
        return {};
    }

    MatchWorld& world = playing.stage ? playing.stage->world() : *playing.world;
    const sim::MatchState& match = playing.stage ? playing.stage->match() : playing.engine.match();
    world.show_escape_menu(playing.stage ? renderer::match_view::MenuOpen::NONE : EscapeMenu::open(playing.engine));
    world.show_wormhead_phase(playing.wormhead_phase);
    FrameTimes times = playing.times();
    if (keeps_colour_ && playing.backend == DrawBackend::SDL) {
        times.round_end_fade = 0;
    }

    WorldFrame drawn = world.frame(match, times);
    return {.drawn = std::move(drawn.world),
            .hud = std::move(drawn.hud),
            .palette = world.palette(),
            .layers = world.layers(),
            .effects = std::move(drawn.effects)};
}

std::optional<MatchEnd> Match::end() const { return playing_->end; }

std::expected<void, std::string> Match::start_recording_stage() {
    MatchPlay& playing = *playing_;
    if (playing.stage) {
        return std::unexpected("the recording stage is already running");
    }

    if (playing.playback) {
        return std::unexpected("the round is playing out");
    }

    if (playing.online && !playing.online->simultaneous()) {
        return std::unexpected("the recording stage needs an offline match or a simultaneous online round");
    }

    if (playing.online && playing.online->simultaneous() &&
        (playing.online->round_phase() != protocol::session::RoundPhase::COMMITTING ||
         playing.online->round_submitted())) {
        return std::unexpected("the online round is not accepting a new recording");
    }

    if (playing.keys == nullptr || playing.world == nullptr || !playing.shown || playing.end) {
        return std::unexpected("the match is not shown and playing");
    }

    const PictureSize stage_size = playing.sizes
                                       ? playing.sizes->hud.value_or(playing.sizes->world)
                                       : PictureSize{.width = playing.shown->width, .height = playing.shown->height};
    playing.stage_clock = FrameClock{};
    playing.stage_timing = EngineTiming(playing.engine.match().frame_time_scale);
    playing.stage_now_ms = playing.now_ms;
    playing.stage_ticks_shown = playing.ticks_shown;
    playing.stage_time_shown = playing.time_shown;
    playing.play_out_finished = false;

    playing.close_escape_menu();
    auto stage = RecordingStage::start(
        playing.engine.match(), playing.settings, sim::match_checksum(playing.engine.match()), playing.keys->input,
        *playing.resources, *playing.world, playing.sound,
        [&playing] { return MatchPlay::clock_ticks(playing.stage_now_ms); }, stage_size.width, stage_size.height,
        playing.online_peers, &playing.team_controls);
    if (!stage) {
        return std::unexpected(std::move(stage.error()));
    }

    playing.stage = std::move(*stage);
    return {};
}

bool Match::recording_stage() const { return playing_->stage != nullptr; }

std::expected<RoundInput, std::string> Match::finish_recording_stage() {
    MatchPlay& playing = *playing_;
    if (!playing.stage) {
        return std::unexpected("no recording stage is running");
    }

    RoundInput input{.team = playing.stage->team(), .frames = playing.stage->log()};
    // Whoever did nothing needs no time to do it again: without a frame the
    // team's time is up as the round opens.
    if (playing.gated() && std::ranges::all_of(input.frames.frames, [](const controls::ActionFrame& frame) {
            return frame.held == controls::ActionBits{} && frame.repeated == controls::ActionBits{};
        })) {
        input.frames.frames.clear();
    }

    // Both recorders allocated TextureIds from 1 on the same GPU caches, so
    // retire the real world's ids and every id the stage still holds or queued,
    // advancing the real world's next id past them so the next upload never
    // collides with a retired id in the same frame.
    if (playing.world) {
        playing.world->forget();
        playing.world->retire_from(playing.stage->world());
    }

    playing.stage.reset();
    return input;
}

std::expected<void, std::string> Match::play_out(const RoundInputs& inputs, std::size_t round) {
    MatchPlay& playing = *playing_;
    if (playing.stage) {
        return std::unexpected("the recording stage is still running");
    }

    if (playing.playback) {
        return std::unexpected("the round is already playing out");
    }

    if (playing.online) {
        return std::unexpected("the play-out needs an offline match");
    }

    if (playing.keys == nullptr || playing.world == nullptr || playing.end) {
        return std::unexpected("the match is not playing");
    }

    for (const RoundInput& entry : inputs) {
        if (entry.team < 1 || entry.team > 6) {
            return std::unexpected("a round input names a team outside the match's six");
        }
    }

    playing.begin_play_out(inputs, round);
    return {};
}

bool Match::playing_out() const { return playing_->playback != nullptr; }

bool Match::play_out_done() const {
    return playing_->play_out_finished || (playing_->playback != nullptr && playing_->playback->done());
}

bool Match::live() const { return playing_->keys != nullptr; }

bool Match::online() const { return playing_->online != nullptr; }

bool Match::online_host() const { return playing_->online != nullptr && playing_->online->session().host(); }

std::int32_t Match::online_local_team() const {
    const MatchPlay& playing = *playing_;
    if (!playing.online) {
        return 0;
    }

    const sim::MatchState& match = playing.engine.match();
    return static_cast<std::int32_t>(sim::round_team(match, match.settings.local_player));
}

std::size_t Match::recording_stage_frames() const {
    return playing_->stage ? playing_->stage->log().frames.size() : std::size_t{0};
}

bool Match::recording_done() const {
    const MatchPlay& playing = *playing_;
    if (!playing.stage) {
        return false;
    }

    return playing.stage->over() || (playing.online && (playing.online->closing() ||
                                                        recording_stage_frames() >= std::size_t{max_round_frames()}));
}

bool Match::recording_closed_early() const {
    const MatchPlay& playing = *playing_;
    return playing.stage && playing.online && playing.online->closing() && !playing.stage->over() &&
           recording_stage_frames() < std::size_t{max_round_frames()};
}

std::optional<std::uint64_t> Match::recording_left_ms() const {
    const MatchPlay& playing = *playing_;
    if (!playing.stage || !playing.online) {
        return std::nullopt;
    }

    const std::size_t most = max_round_frames();
    const std::uint64_t frames_left = most - std::min(recording_stage_frames(), most);
    const std::uint64_t most_left = frames_left * FrameClock::FRAME_MS;
    if (!playing.gated()) {
        return most_left;
    }

    const std::optional<std::int32_t> left = playing.stage->time_left_ms();
    if (!left) {
        return std::nullopt;
    }

    return std::min(most_left, static_cast<std::uint64_t>(std::max(*left, 0)));
}

bool Match::simultaneous() const { return playing_->online != nullptr && playing_->online->simultaneous(); }

std::uint32_t Match::round_number() const { return playing_->online ? playing_->online->round_number() : 0; }

std::uint16_t Match::max_round_frames() const {
    return playing_->online ? playing_->online->max_round_frames() : std::uint16_t{0};
}

bool Match::online_round_submitted() const { return playing_->online && playing_->online->round_submitted(); }

protocol::session::RoundPhase Match::online_round_phase() const {
    return playing_->online ? playing_->online->round_phase() : protocol::session::RoundPhase::IDLE;
}

std::expected<std::size_t, std::string> Match::submit_online_round(const RoundInput& input) {
    protocol::session::RoundNonce nonce{};
    if (!sdl::fill_random_bytes(nonce)) {
        return std::unexpected("the system random generator failed");
    }

    return submit_online_round(input, nonce);
}

std::expected<std::size_t, std::string> Match::submit_online_round(const RoundInput& input,
                                                                   const protocol::session::RoundNonce& nonce) {
    MatchPlay& playing = *playing_;
    if (!playing.online || !playing.online->simultaneous()) {
        return std::unexpected("the match does not use simultaneous online rounds");
    }

    return playing.online->submit_round(input, nonce, sim::match_checksum(playing.engine.match()));
}

const std::vector<protocol::session::RoundFault>& Match::last_round_faults() const {
    return playing_->last_round_faults;
}

std::optional<std::uint32_t> Match::last_round_faults_round() const { return playing_->last_round_faults_round; }

bool Match::last_round_left_out() const { return playing_->last_round_left_out; }

const std::vector<std::uint8_t>& Match::parted_peers() const { return playing_->parted_peers; }

std::string Match::online_peer_name(std::uint8_t peer) const {
    const MatchPlay& playing = *playing_;
    if (!playing.online) {
        return {};
    }

    const std::size_t count =
        std::min<std::size_t>(playing.settings.participant_count, playing.settings.participants.size());
    if (std::size_t{peer} >= count) {
        return {};
    }

    return utils::utf8_from_windows_1252(playing.settings.participants.at(std::size_t{peer}).name);
}

bool Match::typing() const {
    if (playing_->stage) {
        return playing_->stage->input().chat().open;
    }

    return playing_->keys != nullptr && playing_->keys->input.chat().open;
}

std::optional<OnlineRoundEnd> Match::finish_online(std::uint32_t random) {
    MatchPlay& playing = *playing_;
    if (!playing.online || playing.online->finished()) {
        return std::nullopt;
    }

    std::optional<sim::RoundResults> results;
    if (playing.end == MatchEnd::ROUND_ENDED) {
        results = playing.engine.results();
    }

    OnlineRoundEnd ended = playing.online->finish(results, playing.folder, random);
    playing.stop_sound();
    spdlog::info("the online round is over at step {}", playing.steps);
    return ended;
}

std::optional<OfflineRoundEnd> Match::finish_offline(std::uint32_t random) {
    MatchPlay& playing = *playing_;
    const std::optional<MatchPlay::OfflineRound> taken = std::exchange(playing.offline, std::nullopt);
    if (!taken || !taken->launched) {
        return std::nullopt;
    }

    const MatchPlay::OfflineRound& round = *taken;
    OfflineRoundEnd ended{.outcome = sim::setup::RoundOutcome::QUIT,
                          .rolling_seed = round.named_map
                                              ? match_setup::named_map_seed(playing.folder, *round.named_map, random)
                                              : round.launched->rolling_seed,
                          .winner = -1,
                          .played = std::nullopt};
    if (playing.end != MatchEnd::ROUND_ENDED) {
        return ended;
    }

    const sim::RoundResults results = playing.engine.results();
    const auto& roster = round.launched->settings.roster;
    if (const std::optional<std::size_t> winner = sim::setup::round_winner(results);
        winner && *winner < roster.size()) {
        // The team selector's alliance byte: the team's colour.
        ended.winner = roster.at(*winner).speech_bank;
    }

    auto counted = sim::setup::count_round(round.request, *round.launched, results);
    if (!counted) {
        spdlog::warn("the round isn't counted: {}", counted.error().detail);
        return ended;
    }

    ended.outcome = counted->outcome;
    if (counted->outcome != sim::setup::RoundOutcome::QUIT) {
        ended.played =
            PlayedRound{.counted = std::move(counted->request), .launched = *round.launched, .results = results};
    }

    spdlog::info(
        "the round is counted: {}",
        counted->outcome == sim::setup::RoundOutcome::NEXT_ROUND
            ? "the match goes on"
            : (counted->outcome == sim::setup::RoundOutcome::MATCH_OVER ? "the match is over" : "back to Match setup"));
    return ended;
}

bool Match::take_minimise() { return std::exchange(playing_->minimise_asked, false); }

std::optional<std::int32_t> Match::take_volume() { return std::exchange(playing_->volume_asked, std::nullopt); }

EscapeMenuShown Match::escape_menu() const {
    switch (EscapeMenu::open(playing_->engine)) {
    case renderer::match_view::MenuOpen::MENU:
        return EscapeMenuShown::MENU;
    case renderer::match_view::MenuOpen::CONFIRMATION:
        return EscapeMenuShown::CONFIRMATION;
    case renderer::match_view::MenuOpen::NONE:
        break;
    }

    return EscapeMenuShown::NONE;
}

std::shared_ptr<sound::MatchSound> Match::sound() const {
    if (playing_->stage) {
        return playing_->stage->sound_shared();
    }

    return playing_->sound;
}

std::size_t Match::steps() const { return playing_->steps; }

std::expected<std::optional<SavedRecording>, std::string> Match::save_recording() {
    MatchPlay& playing = *playing_;
    const std::optional<RoundLog> log = std::exchange(playing.log, std::nullopt);
    if (!log) {
        return std::nullopt;
    }

    // The engine's release ends the record stream with the round's end.
    playing.engine.finish();
    const std::vector<sim::Command> recorded = playing.engine.take_recorded();
    auto saved = log->save(playing.folder, recorded);
    if (!saved) {
        return std::unexpected(std::move(saved.error()));
    }

    spdlog::info("the round's recording is saved as {}", saved->name);
    return *std::move(saved);
}

std::uint32_t Match::checksum() const { return sim::match_checksum(playing_->engine.match()); }

}  // namespace wh::game

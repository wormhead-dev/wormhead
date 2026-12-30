// SPDX-License-Identifier: GPL-3.0-or-later
// wh-sim-replay: plays replays through wh-sim and checks them against their
// own checksums.
//
//   wh-sim-replay [--game-dir DIR] [--max-steps N] FILE.WAgame|DIRECTORY...
//   wh-sim-replay --list FROM TO FILE.WAgame
//   wh-sim-replay --check FILE.wasim|DIRECTORY...
//   wh-sim-replay --max-steps N --entities FILE.WAgame
//   wh-sim-replay [--game-dir DIR] [--max-steps N] --audio OUT.wav FILE.WAgame
//   wh-sim-replay [--game-dir DIR] [--max-steps N] --sound-check FILE.WAgame|DIRECTORY...
//
// The game's folder is --game-dir's, else WA_GAME_DIR's, else the current
// folder.
//
// Each replay is set up from its header and map alone
// (wh::match_setup::set_up_match), its start checksum checked against
// command 9, then its commands played step by step with every command 8
// checked against wh-sim's last sync point. A checksum missing when it is due
// is counted, and the replay plays on, as in WA.exe; so is one that names
// another frame, which is compared with nothing. One that never comes or names
// another frame is no failure, but the replay's line and the tally say that not
// every check was made. One line per replay: where it stopped and why. --list
// prints the commands of steps FROM to TO (from 0) instead, one step a line.
//
// --entities prints every entity after the last step played (with
// --max-steps, after step N), for finding what a step that differs touched.
//
// --check plays recordings WA.exe made of replays (the recordings dataset,
// WH_RECORDINGS_DIR) instead: from WA.exe's state before the
// first step, each step's digests of the state are compared with WA.exe's,
// without WA.exe, and wh-sim takes the match over where WA.exe changed its
// state between steps. One line per recording: the steps that matched, and
// the first that did not or the part not ported that it reached.
//
// --audio plays one replay as above and writes what wh-audio's classic
// director makes of its sound cues to OUT.wav (44,100 Hz, 16-bit stereo), the
// game's own samples and the teams' speech (wh::match_setup::speech_places), the
// camera on the turn's last worm or blast (the view is not simulated), at
// WA.exe's default stereo separation. No music: the replay's playlist is not
// read.
//
// --sound-check plays each replay twice, without sound and with the classic
// director and the mixer, and says whether the match played the same both
// times (the sound never decides the match). Then
// it lists the effects the match asked for that the game's files do not have
// and the lines the teams' banks lack (silent in WA.exe too),
// the most voices started and not yet stopped at once (WA.exe has 8), the
// queued sounds dropped past a step's 16 (as WA.exe drops them), and the
// voices that finished but were never let go at the end (a leak).
#include <wh/assets/dir_archive.hh>
#include <wh/assets/maps/land.hh>
#include <wh/assets/pictures/palette_registry.hh>
#include <wh/audio/bank/classic_bank.hh>
#include <wh/audio/classic/classic_director.hh>
#include <wh/audio/director/match_view.hh>
#include <wh/audio/mixer/mixer.hh>
#include <wh/filesystem/game_folder.hh>
#include <wh/match_engine/playback.hh>
#include <wh/match_setup/game_data_loader.hh>
#include <wh/match_setup/game_schemes.hh>
#include <wh/match_setup/match_setup.hh>
#include <wh/match_setup/replay_map.hh>
#include <wh/match_setup/replay_request.hh>
#include <wh/match_setup/replay_speech.hh>
#include <wh/protocol/wagame.hh>
#include <wh/protocol/wagame_header.hh>
#include <wh/renderer/art/match_art.hh>
#include <wh/renderer/match_view/world/land_follower.hh>
#include <wh/sim/match.hh>
#include <wh/sim/match_observer.hh>
#include <wh/sim/recording/recording.hh>

#include <algorithm>
#include <array>
#include <charconv>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <expected>
#include <filesystem>
#include <format>
#include <fstream>
#include <iostream>
#include <iterator>
#include <limits>
#include <map>
#include <memory>
#include <optional>
#include <print>
#include <set>
#include <span>
#include <string>
#include <string_view>
#include <system_error>
#include <type_traits>
#include <utility>
#include <variant>
#include <vector>

namespace {

namespace fs = std::filesystem;
namespace wagame = wh::protocol::wagame;

std::vector<std::uint8_t> file_bytes(const fs::path& path) {
    std::ifstream in(path, std::ios::binary);
    std::vector<std::uint8_t> bytes;
    std::ranges::transform(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>(),
                           std::back_inserter(bytes), [](char byte) { return static_cast<std::uint8_t>(byte); });
    return bytes;
}

std::string_view kind_name(wh::match_engine::Divergence::Kind kind) {
    switch (kind) {
    case wh::match_engine::Divergence::Kind::START_CHECKSUM:
        return "start checksum";
    case wh::match_engine::Divergence::Kind::SYNC_CHECKSUM:
        return "sync checksum";
    case wh::match_engine::Divergence::Kind::NO_SYNC_POINT:
        return "checksum for a frame that was no sync point";
    }

    return "check";
}

// Every entity in the world's order: its kind's tag, layer, place, speed and
// collision layers.
void print_entities(const wh::sim::MatchState& state) {
    for (std::size_t index = 0; index < state.world.entities.size(); ++index) {
        const wh::sim::ObjectId id = state.world.entities[index];
        const auto* const node = state.objects.find(id);
        if (node == nullptr) {
            continue;
        }

        std::visit(
            [&](const auto& object) {
                if constexpr (requires { object.entity.block; }) {
                    const wh::sim::EntityBlock& block = object.entity.block;
                    std::println(
                        "  {:3} tag {:2} layer {:2} shape {:3} x {:#010x} y {:#010x} speed {:#010x} {:#010x} "
                        "collides {:#010x} state {} resting {}",
                        index, std::to_underlying(std::remove_cvref_t<decltype(object)>::KIND_TAG),
                        std::to_underlying(block.layer), block.shape, static_cast<std::uint32_t>(block.x.raw()),
                        static_cast<std::uint32_t>(block.y.raw()), static_cast<std::uint32_t>(block.speed_x.raw()),
                        static_cast<std::uint32_t>(block.speed_y.raw()), block.collides_with, block.state,
                        block.resting);
                }
            },
            node->kind);
    }

    for (const auto& node : state.objects) {
        const auto* const fire = std::get_if<wh::sim::Fire>(&node.kind);
        if (fire == nullptr || node.removed) {
            continue;
        }

        const wh::sim::FireBlock& block = fire->block;
        std::println("  fire slot {:2} frame {} heat {:#06x} x {:#010x} y {:#010x} spread {} generations {}",
                     block.registry_slot, block.registered_frame, static_cast<std::uint32_t>(block.heat),
                     static_cast<std::uint32_t>(block.x.raw()), static_cast<std::uint32_t>(block.y.raw()),
                     block.spread_timer_ms, block.launch.generations);
    }
}

// The mixer, with the voices it was asked for counted: those started and
// not yet stopped, and the most at once.
class CountingSink final : public wh::audio::VoiceSink {
public:
    explicit CountingSink(wh::audio::Mixer& mixer) : mixer_(&mixer) {}

    wh::audio::VoiceId start(const wh::audio::VoiceStart& voice) override {
        const wh::audio::VoiceId id = mixer_->start(voice);
        if (id != wh::audio::NO_VOICE) {
            live_.push_back(id);
            peak_ = std::max(peak_, live_.size());
        }

        return id;
    }

    void stop(wh::audio::VoiceId voice) override {
        std::erase(live_, voice);
        mixer_->stop(voice);
    }

    void set_rate(wh::audio::VoiceId voice, std::uint32_t rate) override { mixer_->set_rate(voice, rate); }

    void set_level(wh::audio::VoiceId voice, std::int32_t level) override { mixer_->set_level(voice, level); }

    void set_pan(wh::audio::VoiceId voice, std::int32_t pan) override { mixer_->set_pan(voice, pan); }

    [[nodiscard]] bool playing(wh::audio::VoiceId voice) const override { return mixer_->playing(voice); }

    [[nodiscard]] std::size_t peak() const { return peak_; }

    // Voices never stopped that have finished playing.
    [[nodiscard]] std::size_t finished_unstopped() const {
        return static_cast<std::size_t>(
            std::ranges::count_if(live_, [this](wh::audio::VoiceId voice) { return !mixer_->playing(voice); }));
    }

private:
    wh::audio::Mixer* mixer_;
    std::vector<wh::audio::VoiceId> live_;
    std::size_t peak_ = 0;
};

// A sound's name for the report: an effect by its number, a line by its
// team and category.
std::string sound_name(const wh::ids::Sound& sound) {
    if (const auto* effect = std::get_if<wh::ids::EffectSample>(&sound)) {
        return std::format("effect {}", static_cast<int>(*effect));
    }

    const auto& line = std::get<wh::ids::SpeechLine>(sound);
    return std::format("team {} line {}", static_cast<int>(line.team), static_cast<int>(line.line));
}

// What --audio needs while a replay plays: the director on the game's
// files and a mixer, a frame of output after each step. For --sound-check
// it counts instead of keeping the samples.
class AudioRun final : public wh::sim::MatchObserver {
public:
    static constexpr std::uint32_t OUTPUT_RATE = 44100;
    static constexpr std::uint32_t FRAMES_PER_STEP = OUTPUT_RATE / 50;
    static constexpr std::int32_t VIEW_WIDTH = 640;
    static constexpr std::int32_t STEREO_SEPARATION = 0x10000;
    static constexpr std::size_t WA_VOICES = 8;  // the game's sound slots

    explicit AudioRun(wh::audio::ClassicBank bank, bool keep_samples = true)
        : bank_(std::move(bank))
        , mixer_(bank_, OUTPUT_RATE)
        , sink_(mixer_)
        , director_(bank_, sink_)
        , keep_samples_(keep_samples) {}

    void on_event(const wh::sim::MatchEvent& event) noexcept override {
        std::visit(
            [this](const auto& cue) {
                using Cue = std::remove_cvref_t<decltype(cue)>;

                if constexpr (std::is_same_v<Cue, wh::sim::SoundQueued> || std::is_same_v<Cue, wh::sim::SoundStarted> ||
                              std::is_same_v<Cue, wh::sim::SoundHeld>) {
                    if (!bank_.resolve(cue.sound)) {
                        (std::holds_alternative<wh::ids::EffectSample>(cue.sound) ? missing_effects_ : missing_lines_)
                            .insert(sound_name(cue.sound));
                    }
                }
            },
            event);
        director_.on_event(event);
    }

    // --sound-check's findings, after the replay.
    [[nodiscard]] std::string report() const {
        const auto list = [](const std::set<std::string>& names) {
            std::string text;

            for (const std::string& name : names) {
                text += std::format("{}{}", text.empty() ? "" : ", ", name);
            }

            return text.empty() ? std::string("none") : text;
        };
        return std::format(
            "{} voices at most, {} queued dropped, {} finished voices never let go, effects missing: {}, "
            "lines the banks lack: {}",
            sink_.peak(), director_.dropped(), sink_.finished_unstopped(), list(missing_effects_),
            list(missing_lines_));
    }

    // A line a team's bank and the common bank both lack is silent in
    // WA.exe too; an effect the game's files lack, a leak or more voices
    // than WA.exe's eight are not.
    [[nodiscard]] bool sound_ok() const {
        return missing_effects_.empty() && sink_.finished_unstopped() == 0 && sink_.peak() <= WA_VOICES;
    }

    // The step's end and its sound, then the next frame's upkeep and its
    // ambience.
    void after_step(const wh::sim::MatchState& state) {
        const wh::audio::SimView view(state);
        director_.end_step(view);
        std::vector<std::int16_t> frame(std::size_t{2} * FRAMES_PER_STEP);
        mixer_.render(frame);

        if (keep_samples_) {
            samples_.insert(samples_.end(), frame.begin(), frame.end());
        }

        director_.frame(view, listener(state), {.stereo = STEREO_SEPARATION});
        director_.presentation(view);
    }

    void start(const wh::sim::MatchState& state) {
        const wh::audio::SimView view(state);
        director_.frame(view, listener(state), {.stereo = STEREO_SEPARATION});
        director_.presentation(view);
    }

    // RIFF WAVE, 16-bit stereo.
    [[nodiscard]] bool write(const fs::path& path) const {
        std::ofstream out(path, std::ios::binary);
        const auto put = [&out](std::uint32_t value, int bytes) {
            for (int index = 0; index < bytes; ++index) {
                out.put(static_cast<char>((value >> (8 * index)) & 0xFFU));
            }
        };
        const auto data = static_cast<std::uint32_t>(samples_.size() * 2);
        out.write("RIFF", 4);
        put(36 + data, 4);
        out.write("WAVEfmt ", 8);
        put(16, 4);
        put(1, 2);
        put(2, 2);
        put(OUTPUT_RATE, 4);
        put(OUTPUT_RATE * 4, 4);
        put(4, 2);
        put(16, 2);
        out.write("data", 4);
        put(data, 4);

        for (const std::int16_t sample : samples_) {
            put(static_cast<std::uint16_t>(sample), 2);
        }

        return static_cast<bool>(out);
    }

private:
    // The camera on the turn's last worm or blast.
    static wh::audio::Listener listener(const wh::sim::MatchState& state) {
        const auto* root = state.objects.find(state.objects.root());
        const auto* manager = root != nullptr ? std::get_if<wh::sim::Manager>(&root->kind) : nullptr;
        if (manager == nullptr) {
            return {.view_width = VIEW_WIDTH};
        }

        return {.camera = {.x = manager->turn.active_worm_x.raw(), .y = manager->turn.active_worm_y.raw()},
                .view_width = VIEW_WIDTH};
    }

    wh::audio::ClassicBank bank_;
    wh::audio::Mixer mixer_;
    CountingSink sink_;
    wh::audio::classic::ClassicDirector director_;
    bool keep_samples_;
    std::vector<std::int16_t> samples_;
    std::set<std::string> missing_effects_;
    std::set<std::string> missing_lines_;
};

// The teams' speech places as WA.exe finds them (wh::match_setup::speech_places),
// a bank's folder looked for in the game folder as the setup looks for it.
wh::match_setup::SpeechPlaces speech_places(const wagame::Header& header, const wh::filesystem::GameFolder& folder) {
    return wh::match_setup::speech_places(header,
                                          [&folder](std::string_view relative) { return folder.has_folder(relative); });
}

// What --sound-check found in a replay's sound.
struct SoundFindings {
    std::string report;
    bool ok = false;
};

// How a replay is heard: not at all, into a WAV file, or counted.
struct Hearing {
    fs::path audio{};                 // --audio's file
    SoundFindings* check = nullptr;  // --sound-check's findings
};

// Every observer a replay has, told in turn.
class Observers final : public wh::sim::MatchObserver {
public:
    void add(wh::sim::MatchObserver* observer) {
        if (observer != nullptr) {
            observers_.push_back(observer);
        }
    }

    [[nodiscard]] wh::sim::MatchObserver* one() {
        if (observers_.size() <= 1) {
            return observers_.empty() ? nullptr : observers_.front();
        }

        return this;
    }

    void delivered(wh::sim::ObjectId id, const wh::sim::Message& message) noexcept override {
        for (wh::sim::MatchObserver* observer : observers_) {
            observer->delivered(id, message);
        }
    }

    void on_event(const wh::sim::MatchEvent& event) noexcept override {
        for (wh::sim::MatchObserver* observer : observers_) {
            observer->on_event(event);
        }
    }

private:
    std::vector<wh::sim::MatchObserver*> observers_;
};

// Below logic version 33 the checksums add the landscape's art: the
// match's art from the plain archive (the one the setup reads), kept up
// with the match (wh::renderer::match_view::LandFollower).
struct ArtRun {
    wh::assets::DirArchive gfx;
    wh::assets::DirArchive water;
    std::optional<wh::assets::DirArchive> level;
    wh::renderer::MatchArt art;
};

std::expected<std::unique_ptr<ArtRun>, std::string> art_run(const wh::filesystem::GameFolder& folder,
                                                            std::span<const std::uint8_t> land_dat,
                                                            std::int32_t logic_version) {
    auto gfx =
        wh::match_setup::open_archive(folder, wh::match_setup::gfx_archive_path(wh::match_setup::GfxArchive::GFX));
    auto water = wh::match_setup::open_archive(folder, wh::match_setup::WATER_ARCHIVE_PATH);
    if (!gfx || !water) {
        return std::unexpected("the game's Gfx.dir or Water.dir does not open");
    }

    // land.dat names the theme's folder; the art reads its colours again.
    wh::assets::PaletteRegistry colours(0, std::numeric_limits<std::uint8_t>::max());
    const auto land = wh::assets::read_land(land_dat, colours);
    if (!land) {
        return std::unexpected("the land does not read");
    }

    auto level = wh::match_setup::open_archive(folder, land->theme_directory + "\\Level.dir");
    const wh::renderer::MatchArtFiles files{
        .gfx = *gfx, .water = *water, .level = level ? &*level : nullptr, .land_dat = land_dat};
    auto art = wh::renderer::build_match_art(files, {.logic_version = logic_version, .headless = true});
    if (!art) {
        return std::unexpected("the match's art does not build");
    }

    return std::make_unique<ArtRun>(
        ArtRun{.gfx = std::move(*gfx), .water = std::move(*water), .level = std::move(level), .art = std::move(*art)});
}

// One replay: the line to print and a short outcome to tally.
std::pair<std::string, std::string> play(const fs::path& path, const wh::filesystem::GameFolder& folder,
                                         std::size_t max_steps, bool entities, const Hearing& hearing = {}) {
    const auto bytes = file_bytes(path);
    const auto file = wagame::parse(bytes);
    if (!file) {
        return {"the file does not parse", "unreadable"};
    }

    const auto header = wagame::parse_header(file->header, file->container_format);
    if (!header) {
        return {"the header does not parse", "unreadable"};
    }

    const auto builtins = wh::match_setup::game_builtin_schemes(folder);
    if (!builtins) {
        return {std::format("the game's built-in schemes don't read (error {}, program error {}, built-in {})",
                            std::to_underlying(builtins.error().error), std::to_underlying(builtins.error().program),
                            builtins.error().index),
                "no built-in schemes"};
    }

    auto request = wh::match_setup::request_from_header(*header, {}, *builtins, file->wormhead_rules);
    if (!request) {
        return {std::format("setup stops: {}", request.error().detail), std::string(request.error().detail)};
    }

    const auto map = wh::match_setup::map_request(file->map_descriptor);
    if (!map) {
        return {std::format("setup stops: {}", map.error().detail), std::string(map.error().detail)};
    }

    request->map = *map;
    const auto source = wh::match_setup::land_source(file->map_descriptor);
    if (!source) {
        return {std::format("setup stops: {}", source.error().detail), std::string(source.error().detail)};
    }

    // The trace keeps the land the setup built, for the art the checksum
    // hashes from some logic versions on.
    wh::match_setup::SetupTrace trace;
    const auto set_up =
        wh::match_setup::set_up_match(*request, *source, folder, wh::match_setup::GfxArchive::GFX, &trace);
    if (!set_up) {
        return {std::format("setup stops: {}", set_up.error().detail), std::string(set_up.error().detail)};
    }

    std::unique_ptr<ArtRun> art;
    std::optional<wh::renderer::match_view::LandFollower> follower;

    if (wh::renderer::match_view::checksum_hashes_art(set_up->built->state.settings.logic_version)) {
        if (trace.land == nullptr) {
            return {"setup stops: the setup built no land", "no art"};
        }

        auto made = art_run(folder, trace.land->land_dat, set_up->built->state.settings.logic_version);
        if (!made) {
            return {std::format("setup stops: {}", made.error()), "no art"};
        }

        art = std::move(*made);
        follower.emplace(art->art.land, art->art.panel, art->art.aim_arrows, set_up->built->state);
    }

    const auto summary = wagame::summarize(file->header, file->container_format);
    const auto commands = wagame::decode_body(file->body, wagame::replay_stream(file->container_format, *summary));
    if (!commands) {
        return {"the body does not decode", "unreadable"};
    }

    std::optional<AudioRun> sound;

    if (!hearing.audio.empty() || hearing.check != nullptr) {
        const wh::audio::FileSource files = [&folder](std::string_view relative) { return folder.read(relative); };
        const wh::match_setup::SpeechPlaces places = speech_places(*header, folder);
        auto bank = wh::audio::ClassicBank::load(files, places.teams, places.common);
        if (!bank) {
            return {"the teams' speech banks do not load", "no audio"};
        }

        sound.emplace(std::move(*bank), !hearing.audio.empty());
        sound->start(set_up->built->state);
    }

    Observers observers;
    observers.add(sound ? &*sound : nullptr);
    observers.add(follower ? &*follower : nullptr);
    wh::match_engine::PlaybackOptions options{
        .max_steps = max_steps,
        .stop_at_unported = true,
        .engine_frames = wagame::engine_runs_frames(file->container_format, *summary),
        .observer = observers.one(),
        .after_step =
            [&sound, &follower](const wh::sim::MatchState& state) {
                if (sound) {
                    sound->after_step(state);
                }

                if (follower) {
                    follower->after_step(state);
                }
            },
        .art_checksum = nullptr};

    if (follower) {
        options.art_checksum = [&follower] { return follower->checksum(); };
    }

    const auto result = wh::match_engine::play_back(set_up->built->state, *commands, set_up->start_checksum, options);

    if (sound && !hearing.audio.empty() && !sound->write(hearing.audio)) {
        return {std::format("{} could not be written", hearing.audio.string()), "no audio"};
    }

    if (sound && hearing.check != nullptr) {
        *hearing.check = {.report = sound->report(), .ok = sound->sound_ok()};
    }

    if (entities) {
        print_entities(set_up->built->state);
    }

    std::string line = std::format("{} steps, {} sync points equal", result.steps, result.sync_checks);

    if (result.other_frame_checks != 0) {
        line += std::format(", {} for other frames", result.other_frame_checks);
    }

    if (result.spurious_checks != 0) {
        line += std::format(", {} with none due", result.spurious_checks);
    }

    if (result.missing_checks != 0) {
        line +=
            std::format(", {} missing when due ({} came late and equal)", result.missing_checks, result.late_checks);
    }

    if (result.divergence) {
        const auto& divergence = *result.divergence;
        if (divergence.kind == wh::match_engine::Divergence::Kind::NO_SYNC_POINT) {
            line += std::format("; {} in step {} (recorded {:#010x})", kind_name(divergence.kind), divergence.step,
                                divergence.recorded);
        } else {
            line += std::format("; {} differs in step {} (recorded {:#010x}, wh-sim {:#010x})",
                                kind_name(divergence.kind), divergence.step, divergence.recorded, divergence.ours);
        }

        return {line, std::format("diverges: {}", kind_name(divergence.kind))};
    }

    if (!result.unported.empty()) {
        line += std::format("; unported in step {}: {}", result.unported_step.value_or(0), result.unported.front());
        return {line, std::format("unported: {}", result.unported.front())};
    }

    // Played to its end, but where a check was due its checksum never came, or
    // the one that came named another frame and was compared with nothing: no
    // failure, but not a plain finish either. The checks WA.exe lets go without
    // a word (with peers and no team of theirs in play) aren't counted, so they
    // don't show here.
    const bool one_never_came = result.missing_checks != result.late_checks;
    if (result.finished && (one_never_came || result.other_frame_checks != 0)) {
        return {line + "; finished, but not every check was made", "finished, but not every check was made"};
    }

    if (result.finished) {
        return {line + "; finished", "finished"};
    }

    return {line + "; stopped at the step limit", "step limit"};
}

// --sound-check: the replay without sound, then with it; the line says
// whether the match played the same, then what the sound found.
std::pair<std::string, std::string> sound_check(const fs::path& path, const wh::filesystem::GameFolder& folder,
                                                std::size_t max_steps) {
    SoundFindings findings;
    const auto [silent, silent_outcome] = play(path, folder, max_steps, false);
    const auto [heard, heard_outcome] = play(path, folder, max_steps, false, {.check = &findings});
    if (heard_outcome == "no audio") {
        return {heard, heard_outcome};
    }

    if (heard != silent) {
        return {std::format("{}; with sound: {}", silent, heard), "sound changed the match"};
    }

    if (findings.report.empty()) {
        return {heard, heard_outcome};
    }

    return {std::format("{}; sound: {}", heard, findings.report), findings.ok ? "sound ok" : "sound: see the line"};
}

// The landscape's digest, hashed again only when its mask changed: most
// steps leave the landscape alone, and hashing it is most of a step's check.
class LandscapeDigest {
public:
    std::uint64_t operator()(const wh::sim::Landscape& landscape) {
        if (!digest_ || landscape.mask.rows != rows_ || landscape.mask.width != width_ ||
            landscape.mask.height != height_ || landscape.clip_left != clip_[0] || landscape.clip_top != clip_[1] ||
            landscape.clip_right != clip_[2] || landscape.clip_bottom != clip_[3] ||
            landscape.indestructible != indestructible_) {
            rows_ = landscape.mask.rows;
            width_ = landscape.mask.width;
            height_ = landscape.mask.height;
            clip_ = {landscape.clip_left, landscape.clip_top, landscape.clip_right, landscape.clip_bottom};
            indestructible_ = landscape.indestructible;
            digest_ = wh::sim::recording::landscape_digest(landscape);
        }

        return *digest_;
    }

private:
    std::optional<std::uint64_t> digest_;
    std::vector<std::uint8_t> rows_;
    decltype(wh::sim::CollisionMask::width) width_{};
    decltype(wh::sim::CollisionMask::height) height_{};
    std::array<decltype(wh::sim::Landscape::clip_left), 4> clip_{};
    decltype(wh::sim::Landscape::indestructible) indestructible_{};
};

// The first digest of WA.exe's state after a step that wh-sim's differs in.
std::string_view difference(const wh::sim::MatchState& state, const wh::sim::recording::Recording& match,
                            const wh::sim::recording::Step& expected, LandscapeDigest& landscape) {
    namespace recording = wh::sim::recording;
    const wh::sim::StateImage image = wh::sim::write_state(state);
    if (recording::digest(image.hashed) != expected.hashed) {
        return "the hashed record";
    }

    if (recording::digest(image.unhashed) != expected.unhashed) {
        return "the unhashed record";
    }

    if (landscape(state.landscape) != expected.landscape) {
        return "the landscape";
    }

    if (recording::transient_digest(wh::sim::transient_of(state), match.digest_names) != expected.transient) {
        return "the state outside the stream";
    }

    return {};
}

// Recordings older than format 6 carry no target or arrow pictures, and older
// than format 5 no landscape cuts; the game's own are the ones WA.exe had.
void fill_pictures(wh::sim::MatchState& state, const wh::sim::setup::GameData* data) {
    if (data == nullptr ||
        std::ranges::any_of(state.setup.target_images, [](const auto& image) { return image.has_value(); })) {
        return;
    }

    state.setup.target_images = data->target_images;
    state.setup.arrow_images = data->arrow_images;

    if (std::ranges::none_of(state.setup.landscape_cuts, [](const auto& cut) { return cut.has_value(); })) {
        state.setup.landscape_cuts = data->landscape_cuts;
    }
}

// One recording, checked against wh-sim: the line to print and its outcome.
std::pair<std::string, std::string> check(const fs::path& path, const wh::filesystem::GameFolder& folder) {
    namespace recording = wh::sim::recording;
    const auto match = recording::decode(file_bytes(path));
    if (!match) {
        return {"the recording does not decode", "unreadable"};
    }

    auto state = recording::starting_state(*match);
    if (!state) {
        return {"no starting state", "unreadable"};
    }

    const auto data =
        wh::match_setup::load_game_data(folder, wh::match_setup::GfxArchive::GFX, {}, state->settings.logic_version);
    const wh::sim::setup::GameData* const pictures = data ? &*data : nullptr;
    fill_pictures(*state, pictures);
    std::size_t takeovers = 0;
    LandscapeDigest landscape;

    for (std::size_t index = 0; index < match->steps.size(); ++index) {
        const recording::Step& expected = match->steps[index];
        if (expected.before) {
            state = recording::state_of(*match, *expected.before);

            if (!state) {
                return {std::format("{} steps equal; step {} has no state to take over", index, index), "unreadable"};
            }

            fill_pictures(*state, pictures);
            ++takeovers;
        }

        wh::sim::before_recorded_step(*state);
        wh::sim::step(*state, expected.commands, expected.input);

        if (!state->unported.parts.empty()) {
            return {std::format("{} steps equal; unported in step {}: {}", index, index, state->unported.parts.front()),
                    std::format("unported: {}", state->unported.parts.front())};
        }

        if (const std::string_view differs = difference(*state, *match, expected, landscape); !differs.empty()) {
            return {std::format("{} steps equal; {} differs after step {}", index, differs, index),
                    std::format("differs: {}", differs)};
        }
    }

    return {std::format("{} steps equal, {} taken over from WA.exe", match->steps.size(), takeovers), "equal"};
}

// The commands of steps `from` to `to`, a step ending with its frame
// command: each id with its payload's words in hex.
int list_steps(const fs::path& path, std::size_t from, std::size_t to) {
    const auto bytes = file_bytes(path);
    const auto file = wagame::parse(bytes);
    if (!file) {
        return 1;
    }

    const auto summary = wagame::summarize(file->header, file->container_format);
    if (!summary) {
        return 1;
    }

    const auto commands = wagame::decode_body(file->body, wagame::replay_stream(file->container_format, *summary));
    if (!commands) {
        return 1;
    }

    std::size_t step = 0;
    std::string line;

    for (const auto& recorded : *commands) {
        const auto& command = recorded.command;

        if (step >= from && step <= to) {
            line += std::format(" {}", static_cast<int>(command.id));
            const std::size_t words = (command.payload_size + 3) / 4;
            if (words != 0) {
                line += '[';

                for (std::size_t index = 0; index < words; ++index) {
                    line += std::format("{}{:x}", index == 0 ? "" : " ",
                                        static_cast<std::uint32_t>(command.payload.word(index)));
                }

                line += ']';
            }
        }

        if (command.id == wh::protocol::commands::Id::FRAME_END) {
            if (step >= from && step <= to) {
                std::println("{}:{}", step, line);
            }

            line.clear();
            ++step;
        }
    }

    return 0;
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
    std::size_t max_steps = SIZE_MAX;
    std::vector<fs::path> given;
    bool checking = false;
    bool entities = false;
    bool sound_checking = false;
    fs::path audio;
    const std::span<char*> arguments(argv, static_cast<std::size_t>(argc));
    for (std::size_t index = 1; index < arguments.size(); ++index) {
        const std::string_view argument = arguments[index];
        if (argument == "--game-dir" && index + 1 < arguments.size()) {
            game_dir = arguments[++index];
        } else if (argument == "--list" && index + 3 < arguments.size()) {
            const auto from = count_of(arguments[index + 1]);
            const auto to = count_of(arguments[index + 2]);
            if (!from || !to) {
                given.clear();
                break;
            }

            return list_steps(arguments[index + 3], *from, *to);
        } else if (argument == "--max-steps" && index + 1 < arguments.size()) {
            const auto value = count_of(arguments[++index]);
            if (!value) {
                given.clear();
                break;
            }

            max_steps = *value;
        } else if (argument == "--check") {
            checking = true;
        } else if (argument == "--entities") {
            entities = true;
        } else if (argument == "--audio" && index + 1 < arguments.size()) {
            audio = arguments[++index];
        } else if (argument == "--sound-check") {
            sound_checking = true;
        } else if (argument.starts_with("--")) {
            // An option the tool does not know, or one without its value.
            given.clear();
            break;
        } else {
            given.emplace_back(argument);
        }
    }

    // A directory holds the mode's files, whichever side of the mode's
    // option it was named on.
    std::vector<fs::path> replays;

    for (const fs::path& path : given) {
        if (!fs::is_directory(path)) {
            replays.push_back(path);
            continue;
        }

        for (const auto& entry : fs::directory_iterator(path)) {
            if (entry.path().extension() == (checking ? ".wasim" : ".WAgame")) {
                replays.push_back(entry.path());
            }
        }
    }

    if (replays.empty()) {
        std::println(std::cerr, "usage: wh-sim-replay [--game-dir DIR] [--max-steps N] FILE.WAgame|DIRECTORY...");
        std::println(std::cerr, "       wh-sim-replay --list FROM TO FILE.WAgame");
        std::println(std::cerr, "       wh-sim-replay [--game-dir DIR] --check FILE.wasim|DIRECTORY...");
        std::println(std::cerr, "       wh-sim-replay [--game-dir DIR] --max-steps N --entities FILE.WAgame");
        std::println(std::cerr, "       wh-sim-replay [--game-dir DIR] [--max-steps N] --audio OUT.wav FILE.WAgame");
        std::println(std::cerr,
                     "       wh-sim-replay [--game-dir DIR] [--max-steps N] --sound-check FILE.WAgame|DIRECTORY...");
        return 2;
    }

    std::ranges::sort(replays);
    const wh::filesystem::GameFolder folder(game_dir);

    if (checking) {
        std::map<std::string, int> outcomes;

        for (const fs::path& path : replays) {
            const auto [line, outcome] = check(path, folder);
            std::println("{}: {}", path.filename().string(), line);
            ++outcomes[outcome];
        }

        std::println("{} recordings:", replays.size());

        for (const auto& [outcome, count] : outcomes) {
            std::println("  {}: {}", outcome, count);
        }

        return 0;
    }

    std::map<std::string, int> outcomes;

    for (const fs::path& path : replays) {
        const auto [line, outcome] = sound_checking ? sound_check(path, folder, max_steps)
                                                    : play(path, folder, max_steps, entities, {.audio = audio});
        std::println("{}: {}", path.filename().string(), line);
        ++outcomes[outcome];
    }

    std::println("{} replays:", replays.size());

    for (const auto& [outcome, count] : outcomes) {
        std::println("  {}: {}", outcome, count);
    }

    return 0;
}

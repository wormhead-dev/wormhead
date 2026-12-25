// SPDX-License-Identifier: GPL-3.0-or-later
// wh::audio::ClassicDirector -- WA.exe 3.8.1's rules for the match's sound
// (docs/design/audio.md, sections 1 and 5.2): the cues of a step played
// through the voice pool and the sounds heard from points, the end-of-step
// queue of 16, the silence gates, the fields the match's objects keep their
// sounds in, and the frame's upkeep.
#pragma once

#include <wh/audio/bank/sound_bank.hh>
#include <wh/audio/classic/ambience.hh>
#include <wh/audio/classic/followed_sounds.hh>
#include <wh/audio/classic/voice_pool.hh>
#include <wh/audio/director/director.hh>
#include <wh/audio/music/music_player.hh>
#include <wh/sim/events/sound.hh>

#include <array>
#include <compare>
#include <cstddef>
#include <cstdint>
#include <map>
#include <optional>
#include <variant>
#include <vector>

namespace wh::audio::classic {

inline constexpr std::size_t QUEUE_LENGTH = 16;

// A sound the engine plays at once on the screen, outside its steps.
struct ScreenSound {
    ids::EffectSample effect{};
    bool full_volume = false;  // the sample number's bit 17
    std::int32_t priority = 0;
    std::int32_t volume = UNIT_VOLUME;
    friend bool operator==(const ScreenSound&, const ScreenSound&) = default;
};

class ClassicDirector final : public Director {
public:
    // `bank`, `sink` and `music` (none: no music) must outlive the director.
    // `options` stand until the first frame brings its own: a master volume
    // set before it takes the music's share from them.
    ClassicDirector(const SoundBank& bank, VoiceSink& sink, MusicPlayer* music = nullptr,
                    const AudioOptions& options = {});
    // Its followed sounds play through its own voices: never copied or moved.
    ~ClassicDirector() override = default;
    ClassicDirector(const ClassicDirector&) = delete;
    ClassicDirector& operator=(const ClassicDirector&) = delete;
    ClassicDirector(ClassicDirector&&) = delete;
    ClassicDirector& operator=(ClassicDirector&&) = delete;

    // A copy of `other`'s state playing through `bank`, `sink` and `music`
    // (copies of what the other played through).
    ClassicDirector(const ClassicDirector& other, const SoundBank& bank, VoiceSink& sink, MusicPlayer* music);

    void on_event(const sim::MatchEvent& event) override;
    void end_step(const MatchView& match) override;
    void frame(const MatchView& match, const Listener& listener, const AudioOptions& options) override;
    void master_volume(std::int32_t volume) override;
    void presentation(const MatchView& match) override;
    void reload() override;

    // The match's objects were numbered anew, the same objects (a state read
    // back from WA.exe or a recording): each slot, followed sound and
    // silenced loop kept for later keeps its object under `ids`' new number.
    // An object `ids` does not name is as one gone: its slots are let go and
    // its sounds are no longer followed.
    void renumber(const std::map<sim::ObjectId, sim::ObjectId>& ids);

    // A sound the engine plays between its steps (the Escape menu's presses,
    // Escape refused): it plays at once, kept by nobody, unless the silence
    // gate holds for the match's frame.
    void play_now(const MatchView& match, const ScreenSound& sound);
    // A sound played straight through the voices, as the weapon panel
    // plays its own: it plays at once, kept by nobody, whatever the silence
    // gate.
    void play_one_shot(const ScreenSound& sound);

    // The loading screen's tick as the progress reaches `percent`: sample
    // 121 at priority 8, its pitch 1 + percent / 100 (above 100 counts as
    // 100), `volume` 16.16 (WA.exe gives the game's volume setting), pan 0,
    // played at once, kept by nobody, with no silence gate as there is no
    // match yet. Ticks still playing when the match starts hold their slots
    // against anything quieter than 8: a match that loads faster than its
    // last eight ticks play loses its first turn's "yes sir" (priority 3).
    void loading_tick(std::int32_t percent, std::int32_t volume);

    // Space cut the instant replay's slow motion short: the untracked
    // voices still playing are let go, the kept ones play on.
    void end_replay_slowdown();

    // The match's sound system is destroyed as the match ends: every voice
    // still in a slot stops, slot by slot.
    void end();

    // The voices, for the tests.
    [[nodiscard]] const VoicePool& voices() const { return pool_; }

    // How many sounds the step's queue holds.
    [[nodiscard]] std::size_t queued() const { return queue_.size(); }

    // How many queued sounds were dropped, a step's 17th and later, as
    // WA.exe drops them.
    [[nodiscard]] std::size_t dropped() const { return dropped_; }

    // How many slots hold something.
    [[nodiscard]] std::size_t slots() const { return held_.size(); }

private:
    // What a slot holds, as the field would in WA.exe: a voice handle or a
    // followed serial (a start that found no voice leaves 0, an empty slot),
    // -1 for a sound the silence stopped, or a silenced loop to start when
    // the silence ends.
    struct Voice {
        std::int32_t handle = 0;
    };

    struct Followed {
        std::uint32_t serial = 0;
    };

    struct Dead {};

    struct Waiting {
        sim::SoundStarted cue;
    };

    using Held = std::variant<Voice, Followed, Dead, Waiting>;

    using Cue = std::variant<sim::SoundQueued, sim::SoundStarted, sim::SoundHeld, sim::SoundLevelSet, sim::SoundStopped,
                             sim::SoundSlotReleased, sim::MusicTurnStarted, sim::MusicTrackLooped>;

    struct SlotKey {
        std::uint32_t owner = 0;
        std::uint8_t field = 0;
        friend bool operator==(const SlotKey&, const SlotKey&) = default;

        friend auto operator<=>(const SlotKey& a, const SlotKey& b) {
            if (const auto order = a.owner <=> b.owner; std::is_neq(order)) {
                return order;
            }

            return a.field <=> b.field;
        }
    };

    struct Queued {
        SampleId sample = 0;
        std::int32_t priority = 0;
        std::int32_t pitch = 0;
        std::int32_t volume = 0;
        sim::SoundSource source;
    };

    void play(const sim::SoundQueued& cue);
    void play(const sim::SoundStarted& cue);
    void play(const sim::SoundHeld& cue);
    void play(const sim::SoundLevelSet& cue);
    void play(const sim::SoundStopped& cue);
    void play(const sim::SoundSlotReleased& cue);
    void play(const sim::MusicTurnStarted& cue);
    void play(const sim::MusicTrackLooped& cue);

    [[nodiscard]] Held start(const sim::SoundStarted& cue);
    void start_once(const sim::SoundStarted& cue);
    void stop(const Held& held);
    void retry_waiting();
    [[nodiscard]] static bool kept_for_later(const Held& held);
    [[nodiscard]] static bool started(const Held& held);
    void flush_queue();
    void hold_ambient(std::optional<Held>& field, ids::EffectSample sound, std::int32_t volume);

    [[nodiscard]] SampleId sample_of(const ids::Sound& sound) const;
    [[nodiscard]] Point point_of(const sim::SoundSource& source) const;
    [[nodiscard]] Point told_point(const sim::SoundSource& source) const;
    [[nodiscard]] sim::ObjectId follower_of(const sim::SoundSource& source) const;
    [[nodiscard]] bool silent(std::uint32_t frame) const;
    [[nodiscard]] Ears ears() const;

    [[nodiscard]] static SlotKey key(sim::SoundSlot slot) { return {.owner = slot.owner.value, .field = slot.field}; }

    const SoundBank* bank_;
    MusicPlayer* music_;
    VoicePool pool_;
    FollowedSounds followed_;
    std::vector<Cue> step_;
    std::vector<Queued> queue_;
    std::map<SlotKey, Held> held_;
    // The ambient loops' fields: the water, the crowd's two halves and the
    // morse.
    enum class AmbientField : std::size_t {
        WATER,
        CROWD_FIRST,
        CROWD_SECOND,
        MORSE,
    };
    Ambience ambience_;
    std::array<std::optional<Held>, 4> ambient_{};
    Listener listener_{};
    AudioOptions options_{};
    std::size_t dropped_ = 0;
    bool hurried_ = false;
    // Set for the length of end_step.
    const MatchView* match_ = nullptr;
};

}  // namespace wh::audio::classic

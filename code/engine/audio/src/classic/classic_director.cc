// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/audio/classic/classic_director.hh>

#include <wh/math/fixed.hh>
#include <wh/math/wrapping.hh>

#include <algorithm>
#include <cstdint>
#include <optional>
#include <type_traits>
#include <utility>
#include <variant>

namespace wh::audio::classic {

namespace {

// A sample id under this is one the silence leaves for later.
constexpr std::uint16_t KEPT_SAMPLE_LIMIT = 0x7F;

// The loading screen's tick: its priority, and the percent it clamps the
// progress to.
constexpr std::int32_t LOADING_TICK_PRIORITY = 8;
constexpr std::int32_t WHOLE_PROGRESS = 100;

template <typename T>
inline constexpr bool IS_CUE = std::is_same_v<T, sim::SoundQueued> || std::is_same_v<T, sim::SoundStarted> ||
                               std::is_same_v<T, sim::SoundHeld> || std::is_same_v<T, sim::SoundLevelSet> ||
                               std::is_same_v<T, sim::SoundStopped> || std::is_same_v<T, sim::SoundSlotReleased> ||
                               std::is_same_v<T, sim::MusicTurnStarted> || std::is_same_v<T, sim::MusicTrackLooped>;

}  // namespace

ClassicDirector::ClassicDirector(const SoundBank& bank, VoiceSink& sink, MusicPlayer* music,
                                 const AudioOptions& options)
    : bank_(&bank)
    , music_(music)
    , pool_(bank, sink)
    , followed_(pool_)
    , options_(options) {}

ClassicDirector::ClassicDirector(const ClassicDirector& other, const SoundBank& bank, VoiceSink& sink,
                                 MusicPlayer* music)
    : bank_(&bank)
    , music_(music)
    , pool_(other.pool_, bank, sink)
    , followed_(other.followed_, pool_)
    , step_(other.step_)
    , queue_(other.queue_)
    , held_(other.held_)
    , ambience_(other.ambience_)
    , ambient_(other.ambient_)
    , listener_(other.listener_)
    , options_(other.options_)
    , dropped_(other.dropped_)
    , hurried_(other.hurried_) {}

void ClassicDirector::on_event(const sim::MatchEvent& event) {
    std::visit(
        [this](const auto& told) {
            if constexpr (IS_CUE<std::decay_t<decltype(told)>>) {
                step_.emplace_back(told);
            }
        },
        event);
}

void ClassicDirector::end_step(const MatchView& match) {
    match_ = &match;

    // Cutting the replay's slow motion short lets go of every untracked
    // voice still playing.
    if (match.replay_hurried() && !hurried_) {
        static_cast<void>(pool_.release_untracked_playing());
    }

    hurried_ = match.replay_hurried();

    for (const Cue& cue : std::exchange(step_, {})) {
        std::visit([this](const auto& told) { play(told); }, cue);
    }

    // A field leaves with its object; its voice plays on.
    std::erase_if(held_, [&match](const auto& entry) { return !match.exists(sim::ObjectId{entry.first.owner}); });
    retry_waiting();
    flush_queue();
    match_ = nullptr;
}

// The frame's upkeep before the engine steps: the master volume and the
// rate scale, then the finished voices let go and the followed sounds
// updated.
void ClassicDirector::frame(const MatchView& match, const Listener& listener, const AudioOptions& options) {
    listener_ = listener;
    options_ = options;
    master_volume(options.master_volume);

    if (options.rate_divisor != 0) {
        pool_.set_rate_scale(options.rate_divisor, options.rate_multiplier);
    }

    pool_.release_finished();
    followed_.update(ears(), [&match](sim::ObjectId object) { return match.position(object); });
}

// The sound system's master volume, and the music's level following it at
// its own percentage.
void ClassicDirector::master_volume(std::int32_t volume) {
    pool_.set_master_volume(volume);

    if (music_ != nullptr) {
        music_->set_volume(math::wrapping_mul(volume, options_.music_percent) / 100);
    }
}

// The match's ambience update before the frame's steps: the water's gurgle,
// the crowd and the morse.
void ClassicDirector::presentation(const MatchView& match) {
    match_ = &match;
    const AmbientVolumes volumes = ambience_.update(match.ambience());
    hold_ambient(ambient_[std::to_underlying(AmbientField::WATER)], ids::EffectSample::UNDER_WATER_LOOP,
                 volumes.underwater);
    hold_ambient(ambient_[std::to_underlying(AmbientField::CROWD_FIRST)], ids::EffectSample::CROWD_PART1,
                 volumes.crowd);
    hold_ambient(ambient_[std::to_underlying(AmbientField::CROWD_SECOND)], ids::EffectSample::CROWD_PART2,
                 volumes.crowd);
    hold_ambient(ambient_[std::to_underlying(AmbientField::MORSE)], ids::EffectSample::MORSE, volumes.morse);
    match_ = nullptr;
}

// The match is rebuilt from a snapshot and its old game objects are
// destroyed. They stop their loops field by field: the morse, the water and
// the crowd's halves, then the flash's rumble and the earthquake's, and the
// objects under them go with their own sounds: each one stops every field
// it keeps one in (a worm's, a projectile's, an object's own sound). Here
// the slots stop slot by slot, by object and field. The home-run jingle's
// field belongs to the match, so it plays on and stays held. The new
// objects' fields are empty.
void ClassicDirector::reload() {
    for (const AmbientField field :
         {AmbientField::MORSE, AmbientField::WATER, AmbientField::CROWD_FIRST, AmbientField::CROWD_SECOND}) {
        std::optional<Held>& held = ambient_[std::to_underlying(field)];
        if (held.has_value()) {
            stop(*held);
        }

        held.reset();
    }

    ambience_.manager_rebuilt();
    std::map<SlotKey, Held> kept;

    for (const auto& [slot, held] : held_) {
        if (slot.field == sim::HOME_RUN_FIELD) {
            kept.emplace(slot, held);
        } else {
            stop(held);
        }
    }

    held_ = std::move(kept);
    followed_.forget_objects();
}

void ClassicDirector::renumber(const std::map<sim::ObjectId, sim::ObjectId>& ids) {
    const auto renumbered = [&ids](sim::ObjectId id) {
        const auto found = ids.find(id);
        return found != ids.end() ? found->second : sim::NO_OBJECT;
    };
    std::map<SlotKey, Held> kept;

    for (auto [slot, held] : held_) {
        if (const sim::ObjectId owner = renumbered(sim::ObjectId{slot.owner}); owner != sim::NO_OBJECT) {
            // A silenced loop starts later from its object, under the new number.
            if (auto* waiting = std::get_if<Waiting>(&held)) {
                waiting->cue.source.object = renumbered(waiting->cue.source.object);
            }

            kept.insert_or_assign(SlotKey{.owner = owner.value, .field = slot.field}, held);
        }
    }

    held_ = std::move(kept);
    followed_.renumber(renumbered);
}

void ClassicDirector::play_now(const MatchView& match, const ScreenSound& sound) {
    if (!silent(match.frame())) {
        play_one_shot(sound);
    }
}

void ClassicDirector::play_one_shot(const ScreenSound& sound) {
    static_cast<void>(pool_.play_untracked({.sample = sample_of(sound.effect),
                                            .loop = false,
                                            .full_volume = sound.full_volume,
                                            .priority = sound.priority,
                                            .pitch = UNIT_VOLUME,
                                            .volume = sound.volume,
                                            .pan = 0}));
}

void ClassicDirector::loading_tick(std::int32_t percent, std::int32_t volume) {
    const std::int32_t progress = std::clamp(percent, 0, WHOLE_PROGRESS);
    static_cast<void>(pool_.play_untracked({.sample = sample_of(ids::EffectSample::LOADING_TICK),
                                            .loop = false,
                                            .full_volume = false,
                                            .priority = LOADING_TICK_PRIORITY,
                                            .pitch = UNIT_VOLUME + (progress << 16) / WHOLE_PROGRESS,
                                            .volume = volume,
                                            .pan = 0}));
}

void ClassicDirector::end_replay_slowdown() { static_cast<void>(pool_.release_untracked_playing()); }

void ClassicDirector::end() { pool_.release_all(); }

// A 17th sound in a step is dropped.
void ClassicDirector::play(const sim::SoundQueued& cue) {
    if (queue_.size() >= QUEUE_LENGTH) {
        ++dropped_;
        return;
    }

    queue_.push_back({.sample = sample_of(cue.sound),
                      .priority = cue.priority,
                      .pitch = cue.pitch.raw(),
                      .volume = cue.volume.raw(),
                      .source = cue.source});
}

void ClassicDirector::play(const sim::SoundStarted& cue) {
    if (cue.boing && !options_.boing) {
        return;
    }

    if (cue.unless_held_in != sim::NO_SLOT && held_.contains(key(cue.unless_held_in))) {
        return;
    }

    if (cue.slot == sim::NO_SLOT) {
        start_once(cue);
        return;
    }

    const SlotKey slot = key(cue.slot);
    if (const auto found = held_.find(slot); found != held_.end()) {
        if (cue.unless_held) {
            return;
        }

        stop(found->second);
        held_.erase(found);
    }

    const Held held = start(cue);
    if (started(held)) {
        held_.insert_or_assign(slot, held);
    }
}

// A worm's or the match's loop each frame: start, re-level or stop the
// slot's loop.
void ClassicDirector::play(const sim::SoundHeld& cue) {
    const auto found = held_.find(key(cue.slot));
    if (found == held_.end()) {
        if (cue.volume.raw() == 0) {
            return;
        }

        play(sim::SoundStarted{.sound = cue.sound,
                               .loop = cue.loop,
                               .full_volume = false,
                               .retry_while_silent = false,
                               .boing = false,
                               .priority = cue.priority,
                               .volume = cue.volume,
                               .source = cue.source,
                               .slot = cue.slot});
        return;
    }

    if (cue.volume.raw() != 0) {
        play(sim::SoundLevelSet{.slot = cue.slot, .volume = cue.volume});
        return;
    }

    stop(found->second);
    held_.erase(found);
}

// The new level of a held sound.
void ClassicDirector::play(const sim::SoundLevelSet& cue) {
    const auto found = held_.find(key(cue.slot));
    if (found == held_.end()) {
        return;
    }

    if (const auto* voice = std::get_if<Voice>(&found->second)) {
        static_cast<void>(pool_.set_volume(voice->handle, cue.volume.raw()));
    } else if (const auto* followed = std::get_if<Followed>(&found->second)) {
        static_cast<void>(followed_.set_volume(followed->serial, cue.volume.raw()));
    }
}

void ClassicDirector::play(const sim::SoundStopped& cue) {
    if (const auto found = held_.find(key(cue.slot)); found != held_.end()) {
        if (cue.keep_waiting && kept_for_later(found->second)) {
            return;
        }

        stop(found->second);
        held_.erase(found);
    }
}

// A turn starts: the playlist may move on to its next track.
void ClassicDirector::play(const sim::MusicTurnStarted& /*cue*/) {
    if (music_ != nullptr) {
        music_->turn_started();
    }
}

void ClassicDirector::play(const sim::MusicTrackLooped& cue) {
    if (music_ != nullptr) {
        music_->play_looped(cue.track);
    }
}

// The slot is let go once its sound has finished. A silenced loop kept for
// later is not let go.
void ClassicDirector::play(const sim::SoundSlotReleased& cue) {
    const auto found = held_.find(key(cue.slot));
    if (found == held_.end() || std::holds_alternative<Waiting>(found->second)) {
        return;
    }

    bool finished = true;

    if (const auto* voice = std::get_if<Voice>(&found->second)) {
        finished = pool_.is_free(voice->handle);
    } else if (const auto* followed = std::get_if<Followed>(&found->second)) {
        finished = followed_.is_free(followed->serial);
    }

    if (!finished) {
        return;
    }

    stop(found->second);
    held_.erase(found);
}

// A sound at an object, at a fixed point or looped in a field: silent (-1)
// while the gate holds or the replay is hurried; a voice handle on the
// screen, a followed serial at a point.
ClassicDirector::Held ClassicDirector::start(const sim::SoundStarted& cue) {
    if (silent(match_->frame() - 1) || match_->replay_hurried()) {
        if (cue.retry_while_silent) {
            return Waiting{.cue = cue};
        }

        return Dead{};
    }

    const PlayRequest request{.sample = sample_of(cue.sound),
                              .loop = cue.loop,
                              .full_volume = cue.full_volume,
                              .priority = cue.priority,
                              .pitch = UNIT_VOLUME,
                              .volume = cue.volume.raw(),
                              .pan = 0};

    if (cue.source.from == sim::Heard::SCREEN) {
        return Voice{.handle = pool_.play_tracked(request)};
    }

    return Followed{.serial = followed_.play(request, told_point(cue.source), follower_of(cue.source), ears())};
}

// A worm's sound at a point and a crate's delivery on the screen: only the
// silence gate, and nobody keeps them.
void ClassicDirector::start_once(const sim::SoundStarted& cue) {
    if (silent(match_->frame() - 1)) {
        return;
    }

    const PlayRequest request{.sample = sample_of(cue.sound),
                              .loop = cue.loop,
                              .full_volume = cue.full_volume,
                              .priority = cue.priority,
                              .pitch = UNIT_VOLUME,
                              .volume = cue.volume.raw(),
                              .pan = 0};

    if (cue.source.from == sim::Heard::SCREEN) {
        static_cast<void>(pool_.play_untracked(request));
    } else {
        static_cast<void>(followed_.play(request, told_point(cue.source), follower_of(cue.source), ears()));
    }
}

// The inline stops: a negative field (silenced) has nothing to stop.
void ClassicDirector::stop(const Held& held) {
    if (const auto* voice = std::get_if<Voice>(&held)) {
        static_cast<void>(pool_.stop(voice->handle));
    } else if (const auto* followed = std::get_if<Followed>(&held)) {
        static_cast<void>(followed_.stop(followed->serial));
    }
}

// A silenced loop of a sample under 127 kept for later: the field holds
// -(0x10000 + sample), which the game's sound checks pass over.
bool ClassicDirector::kept_for_later(const Held& held) {
    const auto* waiting = std::get_if<Waiting>(&held);
    if (waiting == nullptr || !waiting->cue.loop) {
        return false;
    }

    const auto* effect = std::get_if<ids::EffectSample>(&waiting->cue.sound);
    return effect != nullptr && std::to_underlying(*effect) < KEPT_SAMPLE_LIMIT;
}

// A start's result in the field: 0 from a start that found no voice is an
// empty slot, which the next tick fills again.
bool ClassicDirector::started(const Held& held) {
    if (const auto* voice = std::get_if<Voice>(&held)) {
        return voice->handle != 0;
    }

    if (const auto* followed = std::get_if<Followed>(&held)) {
        return followed->serial != 0;
    }

    return true;
}

// What a projectile does where the silence ends: at the mark, or at the
// sync point after Space cut the instant replay short. A silenced loop
// starts once the silence has ended, from where its object is then.
void ClassicDirector::retry_waiting() {
    for (auto entry = held_.begin(); entry != held_.end();) {
        const auto* waiting = std::get_if<Waiting>(&entry->second);
        if (waiting == nullptr) {
            ++entry;
            continue;
        }

        sim::SoundStarted cue = waiting->cue;
        const Point now = point_of(cue.source);
        cue.source.x = math::Fixed::from_raw(now.x);
        cue.source.y = math::Fixed::from_raw(now.y);
        entry->second = start(cue);

        // The field takes the start's result; 0 leaves the slot empty.
        if (started(entry->second)) {
            ++entry;
        } else {
            entry = held_.erase(entry);
        }
    }
}

// The step's queue at its end: nothing while the replay is hurried; else
// each sound in order, unless the silence gate holds for the frame the step
// has moved on to.
void ClassicDirector::flush_queue() {
    const std::vector<Queued> sounds = std::exchange(queue_, {});

    if (match_->replay_hurried() || silent(match_->frame())) {
        return;
    }

    for (const Queued& sound : sounds) {
        const PlayRequest request{.sample = sound.sample,
                                  .loop = false,
                                  .full_volume = false,
                                  .priority = sound.priority,
                                  .pitch = sound.pitch,
                                  .volume = sound.volume,
                                  .pan = 0};

        if (sound.source.from == sim::Heard::SCREEN) {
            static_cast<void>(pool_.play_untracked(request));
        } else {
            static_cast<void>(followed_.play(request, point_of(sound.source), follower_of(sound.source), ears()));
        }
    }
}

SampleId ClassicDirector::sample_of(const ids::Sound& sound) const { return bank_->resolve(sound).value_or(0); }

// A queued sound at an object is heard from where the object is when the
// queue plays, or from where it was told if it has left.
Point ClassicDirector::point_of(const sim::SoundSource& source) const {
    const Point told = told_point(source);

    if (source.from != sim::Heard::OBJECT) {
        return told;
    }

    return match_->position(source.object).value_or(told);
}

// A sound started at once is heard from where its object was when it was
// told, or from its point, the cursor's included.
Point ClassicDirector::told_point(const sim::SoundSource& source) const {
    return {.x = source.x.raw(), .y = source.y.raw()};
}

sim::ObjectId ClassicDirector::follower_of(const sim::SoundSource& source) const {
    return source.from == sim::Heard::OBJECT && match_->exists(source.object) ? source.object : sim::NO_OBJECT;
}

// A loop the match keeps in a field: started when empty, re-levelled while
// held, stopped at 0; -1 (here Dead) while the silence stopped it, and
// empty again when no voice took it.
void ClassicDirector::hold_ambient(std::optional<Held>& field, ids::EffectSample sound, std::int32_t volume) {
    constexpr std::int32_t AMBIENT_PRIORITY = 9;

    if (volume == 0) {
        if (field.has_value()) {
            stop(*field);
        }

        field.reset();
        return;
    }

    if (field.has_value()) {
        if (const auto* voice = std::get_if<Voice>(&*field)) {
            static_cast<void>(pool_.set_volume(voice->handle, volume));
        }

        return;
    }

    if (silent(match_->frame()) || match_->replay_hurried()) {
        field = Dead{};
        return;
    }

    const std::int32_t handle = pool_.play_tracked({.sample = sample_of(sound),
                                                    .loop = true,
                                                    .full_volume = false,
                                                    .priority = AMBIENT_PRIORITY,
                                                    .pitch = UNIT_VOLUME,
                                                    .volume = volume,
                                                    .pan = 0});
    if (handle != 0) {
        field = Voice{.handle = handle};
    }
}

// Whether the silence gate holds for `frame`.
bool ClassicDirector::silent(std::uint32_t frame) const {
    return options_.silent || frame < options_.silent_until_frame;
}

Ears ClassicDirector::ears() const {
    return {.camera = listener_.camera, .display_width = listener_.view_width, .stereo = options_.stereo};
}

}  // namespace wh::audio::classic

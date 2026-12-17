// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/audio/director/rollback_sounds.hh>

#include <algorithm>
#include <cstddef>
#include <iterator>
#include <type_traits>
#include <utility>

namespace wh::audio {

namespace {

using Cue = RollbackSounds::Cue;

template <typename T>
inline constexpr bool IS_CUE = std::is_same_v<T, sim::SoundQueued> || std::is_same_v<T, sim::SoundStarted> ||
                               std::is_same_v<T, sim::SoundHeld> || std::is_same_v<T, sim::SoundLevelSet> ||
                               std::is_same_v<T, sim::SoundStopped> || std::is_same_v<T, sim::SoundSlotReleased> ||
                               std::is_same_v<T, sim::MusicTurnStarted> || std::is_same_v<T, sim::MusicTrackLooped>;

// The cues among a step's events.
std::vector<Cue> cues_of(std::span<const sim::MatchEvent> events) {
    std::vector<Cue> cues;

    for (const sim::MatchEvent& event : events) {
        std::visit(
            [&cues](const auto& told) {
                if constexpr (IS_CUE<std::decay_t<decltype(told)>>) {
                    cues.emplace_back(told);
                }
            },
            event);
    }

    return cues;
}

// A sound no slot keeps past its playing, as a rollback counts what was
// heard: the end-of-step queue's, a start no slot keeps or a slot's sound
// that does not loop, and the music's moves.
bool one_shot(const Cue& cue) {
    if (const auto* started = std::get_if<sim::SoundStarted>(&cue)) {
        return started->slot == sim::NO_SLOT || !started->loop;
    }

    return std::holds_alternative<sim::SoundQueued>(cue) || std::holds_alternative<sim::MusicTurnStarted>(cue) ||
           std::holds_alternative<sim::MusicTrackLooped>(cue);
}

// Heard from the same kind of place and the same object: where the point or
// the object was when the cue was told is passed over, as a guess moves
// things a little.
bool same_source(const sim::SoundSource& a, const sim::SoundSource& b) {
    return a.from == b.from && a.object == b.object;
}

bool same_sound(const sim::SoundStarted& a, const sim::SoundStarted& b) {
    return a.sound == b.sound && a.loop == b.loop && same_source(a.source, b.source);
}

// Two one-shots alike, whatever their levels, pitches and priorities.
bool same_one_shot(const Cue& a, const Cue& b) {
    if (a.index() != b.index()) {
        return false;
    }

    if (const auto* queued = std::get_if<sim::SoundQueued>(&a)) {
        const auto& other = std::get<sim::SoundQueued>(b);
        return queued->sound == other.sound && same_source(queued->source, other.source);
    }

    if (const auto* started = std::get_if<sim::SoundStarted>(&a)) {
        const auto& other = std::get<sim::SoundStarted>(b);
        return same_sound(*started, other) && started->slot == other.slot;
    }

    if (const auto* looped = std::get_if<sim::MusicTrackLooped>(&a)) {
        return looped->track == std::get<sim::MusicTrackLooped>(b).track;
    }

    return true;
}

// A slot's sound started again: the slot has just been stopped, and the
// steps judged the start against the slot it waits on as they took it.
sim::SoundStarted again(sim::SoundStarted start) {
    start.unless_held = false;
    start.unless_held_in = sim::NO_SLOT;
    return start;
}

sim::MatchEvent event_of(const Cue& cue) {
    return std::visit([](const auto& told) { return sim::MatchEvent{told}; }, cue);
}

}  // namespace

void RollbackSounds::on_event(const sim::MatchEvent& event) {
    std::visit(
        [this](const auto& told) {
            if constexpr (IS_CUE<std::decay_t<decltype(told)>>) {
                step_.emplace_back(told);
            }
        },
        event);
}

void RollbackSounds::end_step(const MatchView& match) {
    Heard& heard = ahead_.emplace_back();
    heard.frame = match.frame();

    for (const Cue& cue : std::exchange(step_, {})) {
        if (hear(heard_, cue) && one_shot(cue)) {
            heard.one_shots.push_back(cue);
        }
    }

    forget_gone(heard_, match);
}

void RollbackSounds::step_final(std::span<const sim::MatchEvent> events, const MatchView& after) {
    for (const Cue& cue : cues_of(events)) {
        static_cast<void>(hear(final_, cue));
    }

    forget_gone(final_, after);

    while (!ahead_.empty() && ahead_.front().frame <= after.frame()) {
        ahead_.pop_front();
    }
}

std::vector<sim::MatchEvent> RollbackSounds::rolled_back(std::span<const AheadSounds> ahead) {
    // What the slots hold and the one-shots raised, as the final steps and
    // the steps now ahead leave them.
    Slots wanted = final_;
    std::deque<Heard> taken;
    std::vector<Cue> raised;

    for (const AheadSounds& step : ahead) {
        Heard& heard = taken.emplace_back();
        heard.frame = step.after->frame();

        for (const Cue& cue : cues_of(step.events)) {
            if (hear(wanted, cue) && one_shot(cue)) {
                heard.one_shots.push_back(cue);
                raised.push_back(cue);
            }
        }

        forget_gone(wanted, *step.after);
    }

    // Each one-shot heard stands for the first one like it raised; the rest
    // were not heard.
    std::vector<Cue> heard_once;
    for (const Heard& heard : ahead_) {
        std::ranges::copy(heard.one_shots, std::back_inserter(heard_once));
    }

    std::vector<bool> fresh;
    fresh.reserve(raised.size());

    for (const Cue& cue : raised) {
        const auto like = std::ranges::find_if(heard_once, [&cue](const Cue& one) { return same_one_shot(one, cue); });
        fresh.push_back(like == heard_once.end());

        if (like != heard_once.end()) {
            heard_once.erase(like);
        }
    }

    // The last one-shot not heard that is `start`, now taken as heard.
    const auto take_fresh = [&raised, &fresh](const sim::SoundStarted& start) {
        for (std::size_t index = raised.size(); index-- > 0;) {
            if (fresh[index] && same_one_shot(raised[index], Cue{start})) {
                fresh[index] = false;
                return true;
            }
        }

        return false;
    };

    std::vector<SlotKey> slots;
    std::ranges::transform(heard_, std::back_inserter(slots), [](const auto& entry) { return entry.first; });
    std::ranges::transform(wanted, std::back_inserter(slots), [](const auto& entry) { return entry.first; });
    std::ranges::sort(slots);
    const auto repeated = std::ranges::unique(slots);
    slots.erase(repeated.begin(), repeated.end());

    // Each slot: a level set when it holds the same sound as heard; else
    // stopped, and its sound started again when it loops or was not heard.
    std::vector<sim::MatchEvent> cues;

    for (const SlotKey& slot : slots) {
        const auto was = heard_.find(slot);
        const auto now = wanted.find(slot);
        const bool had = was != heard_.end();
        const bool has = now != wanted.end();

        if (had && has && same_sound(was->second, now->second)) {
            if (was->second.volume != now->second.volume) {
                cues.emplace_back(sim::SoundLevelSet{.slot = now->second.slot, .volume = now->second.volume});
            }

            continue;
        }

        if (had) {
            cues.emplace_back(sim::SoundStopped{.slot = was->second.slot, .keep_waiting = false});
        }

        if (has && (now->second.loop || take_fresh(now->second))) {
            cues.emplace_back(again(now->second));
        }
    }

    // Then the one-shots nobody keeps that were not heard, in their order. A
    // slot's that its slot no longer holds has had its time.
    for (std::size_t index = 0; index < raised.size(); ++index) {
        const auto* started = std::get_if<sim::SoundStarted>(&raised[index]);
        if (fresh[index] && (started == nullptr || started->slot == sim::NO_SLOT)) {
            cues.push_back(event_of(raised[index]));
        }
    }

    heard_ = std::move(wanted);
    ahead_ = std::move(taken);
    return cues;
}

void RollbackSounds::reload() {
    heard_.clear();
    final_.clear();
    ahead_.clear();
}

// What a cue leaves in the slots, as ClassicDirector plays it into its
// fields: a start fills its slot unless the slot, or the slot it waits on,
// holds a sound already; a hold starts, re-levels or empties its slot; a
// level is set; a stop empties the slot. False for a start so refused.
// Whether a voice was free, the silence and how long a sound plays are the
// director's own: a slot let go once its sound has played is taken as
// holding it still.
bool RollbackSounds::hear(Slots& slots, const Cue& cue) {
    if (const auto* started = std::get_if<sim::SoundStarted>(&cue)) {
        if ((started->unless_held_in != sim::NO_SLOT && slots.contains(key(started->unless_held_in))) ||
            (started->unless_held && slots.contains(key(started->slot)))) {
            return false;
        }

        if (started->slot != sim::NO_SLOT) {
            slots.insert_or_assign(key(started->slot), *started);
        }
    } else if (const auto* held = std::get_if<sim::SoundHeld>(&cue)) {
        const SlotKey slot = key(held->slot);
        if (held->volume.raw() == 0) {
            slots.erase(slot);
        } else if (const auto found = slots.find(slot); found != slots.end()) {
            found->second.volume = held->volume;
        } else {
            slots.emplace(slot, sim::SoundStarted{.sound = held->sound,
                                                  .loop = held->loop,
                                                  .priority = held->priority,
                                                  .volume = held->volume,
                                                  .source = held->source,
                                                  .slot = held->slot});
        }
    } else if (const auto* level = std::get_if<sim::SoundLevelSet>(&cue)) {
        if (const auto found = slots.find(key(level->slot)); found != slots.end()) {
            found->second.volume = level->volume;
        }
    } else if (const auto* stopped = std::get_if<sim::SoundStopped>(&cue)) {
        slots.erase(key(stopped->slot));
    }

    return true;
}

// A slot leaves with its object, as the director's do at a step's end.
void RollbackSounds::forget_gone(Slots& slots, const MatchView& match) {
    std::erase_if(slots, [&match](const auto& entry) { return !match.exists(sim::ObjectId{entry.first.owner}); });
}

}  // namespace wh::audio

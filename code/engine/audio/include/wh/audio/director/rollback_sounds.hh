// SPDX-License-Identifier: GPL-3.0-or-later
// wh::audio::RollbackSounds -- a director set right after the match took
// steps back. Under WORMHEAD's realtime rule (docs/plans/realtime.md, RT2) a
// machine takes steps ahead of its peers' parts, guessing them, and its
// director hears those steps as they are taken; when a guess was wrong the
// match goes back and takes the steps since again, quietly
// (wh::match_engine::EngineOptions::after_rollback). This keeps what each object's
// slot holds as the director heard it and as the final steps leave it, and
// the one-shots heard of the steps not yet final. After a rollback it names
// the cues that set the director right, told to it as a step of their own: a
// slot that now holds another sound or none is stopped, a loop it now holds
// starts again, and so does a one-shot it holds that was not heard; then the
// one-shots nobody keeps that only the steps taken again raised, late but
// once. What a guess made heard stays heard. WA.exe takes no step back: a
// director outside the rule never hears these cues.
#pragma once

#include <wh/audio/director/match_view.hh>
#include <wh/sim/events/match_event.hh>
#include <wh/sim/events/sound.hh>

#include <compare>
#include <cstdint>
#include <deque>
#include <map>
#include <span>
#include <variant>
#include <vector>

namespace wh::audio {

// A step taken ahead as a rollback leaves it: its events, as last taken, and
// the match after it (which must outlive the call).
struct AheadSounds {
    std::span<const sim::MatchEvent> events;
    const MatchView* after = nullptr;
};

class RollbackSounds {
public:
    // The cues kept: a director's.
    using Cue = std::variant<sim::SoundQueued, sim::SoundStarted, sim::SoundHeld, sim::SoundLevelSet, sim::SoundStopped,
                             sim::SoundSlotReleased, sim::MusicTurnStarted, sim::MusicTrackLooped>;

    // A cue of the step the director hears (its on_event); anything else is
    // passed over.
    void on_event(const sim::MatchEvent& event);
    // The step heard has ended (the director's end_step): what its cues
    // leave in the slots, and its one-shots, kept until the step is final.
    void end_step(const MatchView& match);
    // A step is the match's for good (EngineOptions::step_final), with its
    // events and the match after it: the one-shots heard of it and of the
    // steps before it are let go.
    void step_final(std::span<const sim::MatchEvent> events, const MatchView& after);
    // The match went back and took the steps now ahead again: the cues that
    // set the director right. What the director heard is then what those
    // steps raised.
    [[nodiscard]] std::vector<sim::MatchEvent> rolled_back(std::span<const AheadSounds> ahead);
    // The match was rebuilt from a snapshot (the director's reload): nothing
    // heard is kept.
    void reload();

private:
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

    // What each slot holds: the start that put its sound there, at its last
    // level.
    using Slots = std::map<SlotKey, sim::SoundStarted>;

    // A step heard and not yet final: the frame after it, and its one-shots.
    struct Heard {
        std::uint32_t frame = 0;
        std::vector<Cue> one_shots;
    };

    [[nodiscard]] static bool hear(Slots& slots, const Cue& cue);
    static void forget_gone(Slots& slots, const MatchView& match);

    [[nodiscard]] static SlotKey key(sim::SoundSlot slot) { return {.owner = slot.owner.value, .field = slot.field}; }

    std::vector<Cue> step_;
    Slots heard_;
    Slots final_;
    std::deque<Heard> ahead_;
};

}  // namespace wh::audio

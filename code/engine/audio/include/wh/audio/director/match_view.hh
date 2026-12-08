// SPDX-License-Identifier: GPL-3.0-or-later
// wh::audio::MatchView -- what the director reads of a match between steps,
// and only then: the frame counter, whether the instant replay's slow motion
// was cut short, where an object is, and what its ambience follows. SimView
// reads wh-sim's state.
#pragma once

#include <wh/audio/classic/ambience.hh>
#include <wh/audio/classic/stereo.hh>
#include <wh/sim/stage/object_id.hh>

#include <cstdint>
#include <optional>

namespace wh::sim {
struct MatchState;
}

namespace wh::audio {

class MatchView {
public:
    virtual ~MatchView() = default;

    // The frame counter after the step: the step itself ran as frame() - 1.
    [[nodiscard]] virtual std::uint32_t frame() const = 0;
    // The instant replay's slow motion was cut short.
    [[nodiscard]] virtual bool replay_hurried() const = 0;
    // Whether `object` is still in the match.
    [[nodiscard]] virtual bool exists(sim::ObjectId object) const = 0;
    // Where `object` is, or nothing once it has left the match or for an
    // object without a place.
    [[nodiscard]] virtual std::optional<classic::Point> position(sim::ObjectId object) const = 0;
    // What the ambient loops follow.
    [[nodiscard]] virtual classic::AmbientState ambience() const = 0;

protected:
    MatchView() = default;
    MatchView(const MatchView&) = default;
    MatchView(MatchView&&) = default;
    MatchView& operator=(const MatchView&) = default;
    MatchView& operator=(MatchView&&) = default;
};

// The view of a wh-sim match (which must outlive it): an object's position
// is its entity's (x, y); objects that are not entities have none.
class SimView final : public MatchView {
public:
    explicit SimView(const sim::MatchState& match) : match_(&match) {}

    [[nodiscard]] std::uint32_t frame() const override;
    [[nodiscard]] bool replay_hurried() const override;
    [[nodiscard]] bool exists(sim::ObjectId object) const override;
    [[nodiscard]] std::optional<classic::Point> position(sim::ObjectId object) const override;
    [[nodiscard]] classic::AmbientState ambience() const override;

private:
    const sim::MatchState* match_;
};

}  // namespace wh::audio

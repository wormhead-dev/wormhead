// SPDX-License-Identifier: GPL-3.0-or-later
// Test helper: a match view whose frame, replay flag and objects a test sets.
#pragma once

#include <wh/audio/director/match_view.hh>

#include <cstdint>
#include <map>
#include <optional>

namespace wh::audio::test {

class FakeView final : public MatchView {
public:
    std::uint32_t frame_counter = 1;
    bool hurried = false;
    // Objects in the match, with their place (nothing: an object without one).
    std::map<std::uint32_t, std::optional<classic::Point>> objects;

    [[nodiscard]] std::uint32_t frame() const override { return frame_counter; }

    [[nodiscard]] bool replay_hurried() const override { return hurried; }

    [[nodiscard]] bool exists(sim::ObjectId object) const override { return objects.contains(object.value); }

    [[nodiscard]] std::optional<classic::Point> position(sim::ObjectId object) const override {
        const auto found = objects.find(object.value);
        return found == objects.end() ? std::nullopt : found->second;
    }

    // What the ambience follows; the hurried flag is the view's own.
    classic::AmbientState ambient{};

    [[nodiscard]] classic::AmbientState ambience() const override {
        classic::AmbientState state = ambient;
        state.replay_hurried = hurried;
        return state;
    }
};

}  // namespace wh::audio::test

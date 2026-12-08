// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/audio/director/match_view.hh>

#include <wh/sim/state/match_state.hh>

#include <optional>
#include <variant>

namespace wh::audio {

std::uint32_t SimView::frame() const { return match_->data.frame.frame; }

bool SimView::replay_hurried() const { return match_->transient.sync.replay_slowdown_over != 0; }

bool SimView::exists(sim::ObjectId object) const {
    const auto* node = match_->objects.find(object);
    return node != nullptr && !node->removed;
}

std::optional<classic::Point> SimView::position(sim::ObjectId object) const {
    const auto* node = match_->objects.find(object);
    if (node == nullptr || node->removed) {
        return std::nullopt;
    }

    return std::visit(
        [](const auto& kind) -> std::optional<classic::Point> {
            if constexpr (requires { kind.entity.block.x; }) {
                return classic::Point{.x = kind.entity.block.x.raw(), .y = kind.entity.block.y.raw()};
            } else if constexpr (requires {
                                     kind.block.x.raw();
                                     kind.block.y.raw();
                                 }) {
                return classic::Point{.x = kind.block.x.raw(), .y = kind.block.y.raw()};
            } else {
                return std::nullopt;
            }
        },
        node->kind);
}

// The manager is the tree's root.
classic::AmbientState SimView::ambience() const {
    classic::AmbientState state{.drowning_worms = match_->transient.drowning_worms,
                                .replaying = match_->transient.sync.replaying != 0,
                                .replay_hurried = replay_hurried()};

    if (const auto* root = match_->objects.find(match_->objects.root())) {
        if (const auto* manager = std::get_if<sim::Manager>(&root->kind)) {
            state.crowd_called = manager->frame.crowd_called != 0;
            state.board_long_hold = manager->frame.board_long_hold != 0;
        }
    }

    return state;
}

}  // namespace wh::audio

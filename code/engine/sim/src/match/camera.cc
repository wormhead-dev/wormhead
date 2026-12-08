// SPDX-License-Identifier: GPL-3.0-or-later
#include <match/camera.hh>

#include <world/physics.hh>
#include <worms/worm.hh>

#include <wh/sim/events/camera.hh>

#include <cstddef>

namespace wh::sim {

namespace {

using math::Fixed;

// The highest a worm is followed from: -9999 pixels.
constexpr Fixed LOWEST_FOLLOWED_Y = Fixed::from_int(-9999);

// It and grow a box alike: its first place sets it.
void grow(FocusBox& box, Fixed x, Fixed y) {
    if (box.used == 0) {
        box.right = x;
        box.left = x;
        box.top = y;
        box.used = 1;
        box.bottom = y;
        return;
    }

    if (x < box.left) {
        box.left = x;
    }

    if (x > box.right) {
        box.right = x;
    }

    if (y < box.top) {
        box.top = y;
    }

    if (y > box.bottom) {
        box.bottom = y;
    }
}

}  // namespace

void record_focus(MatchState& match, Fixed x, Fixed y, std::int32_t reason) {
    if (match.data.random.event_this_turn != 0) {
        return;
    }

    if (reason < 0 || static_cast<std::size_t>(reason) >= FOCUS_REASON_COUNT) {
        match.unported.note("a camera reason past the fourteen");
        return;
    }

    grow(match.transient.camera_focus.by_reason[static_cast<std::size_t>(reason)], x, y);
}

void record_focus(MatchState& match, Fixed x, Fixed y, FocusReason reason) {
    record_focus(match, x, y, static_cast<std::int32_t>(reason));
}

void record_weapon_focus(MatchState& match, Fixed x, Fixed y, bool drowned) {
    const MatchSetup& setup = match.setup;
    const bool on_map = x >= setup.map_left && x <= setup.map_right && y >= setup.map_top;
    const FocusReason reason = drowned  ? FocusReason::SUNK_WEAPON
                               : on_map ? FocusReason::WEAPON
                                        : FocusReason::WEAPON_OFF_MAP;
    record_focus(match, x, y, reason);
}

void clear_focus(MatchState& match) {
    CameraFocus& focus = match.transient.camera_focus;
    for (FocusBox& box : focus.by_reason) {
        box.used = 0;
    }

    focus.set.used = 0;
}

void reset_focus(MatchDelivery& delivery, std::int32_t level) {
    MatchState& match = delivery.context();
    match.transient.camera_focus.level = level;
    clear_focus(match);
    delivery.emit(CameraFocusReset{.level = level});
}

void set_focus(MatchState& match, Fixed x, Fixed y) {
    FocusBox& box = match.transient.camera_focus.set;
    box.used = 0;
    grow(box, x, y);
}

Fixed half_of_pixels(std::int32_t pixels) { return Fixed::from_raw(Fixed::from_int(pixels).raw() / 2); }

void record_worm_focus(MatchState& match, const Worm& worm) {
    const EntityBlock& entity = worm.entity.block;
    const Fixed x = entity.x;
    const Fixed y = entity.y;
    if (y < LOWEST_FOLLOWED_Y || y.whole() >= match.data.frame.lowest_spawn_y) {
        return;
    }

    const WormBlock& block = worm.block;
    if (block.has_turn != 0) {
        const bool local = match.transient.sync.replaying == 0 && block.team >= 1 &&
                           block.team <= match.settings.roster.size() &&
                           match.settings.roster[block.team - 1].player == match.settings.local_player;
        record_focus(match, x, y, local ? FocusReason::TURN_WORM : FocusReason::OTHER_TURN_WORM);
        return;
    }

    if (state_of(worm) == WormState::DROWNING) {
        record_focus(match, x, y, FocusReason::DROWNING_WORM);
        return;
    }

    if (physically_active(entity)) {
        record_focus(match, x, y, FocusReason::MOVING_WORM);
        return;
    }

    const MatchSetup& setup = match.setup;
    const bool on_map = x >= setup.map_left && x <= setup.map_right && y >= setup.map_top;
    record_focus(match, x, y, on_map ? FocusReason::RESTING_WORM : FocusReason::WORM_OFF_MAP);
}

}  // namespace wh::sim

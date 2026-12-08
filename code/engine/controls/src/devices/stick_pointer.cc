// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/controls/devices/stick_pointer.hh>

#include <wh/controls/events/control.hh>
#include <wh/controls/events/gamepad_axis.hh>

#include <algorithm>
#include <cmath>
#include <optional>

namespace wh::controls {

namespace {

// The stick at its edge.
constexpr std::int64_t EDGE = 32767;
// The fastest a player may ask, so the products below stay in 64 bits.
constexpr std::int64_t FASTEST_ALLOWED = 100'000;
constexpr std::int64_t MILLI = 1000;
constexpr std::int64_t NANO = 1'000'000'000;

// The whole square root of `value`, a stick's length squared (at most
// 2 * 32768^2, below 2^32): a double holds it exactly and its square root is
// correctly rounded, so the root's whole part is the whole root (true below
// 2^52).
[[nodiscard]] std::int64_t whole_root(std::int64_t value) {
    return static_cast<std::int64_t>(std::sqrt(static_cast<double>(value)));
}

// The whole pixels of `remainder`, taken from it.
[[nodiscard]] std::int32_t take_whole(std::int64_t& remainder) {
    const std::int64_t whole = remainder / NANO;
    remainder -= whole * NANO;
    return static_cast<std::int32_t>(whole);
}

}  // namespace

std::optional<StickPointerOptions> stick_of(Control control) {
    if (control.kind() != ControlKind::GAMEPAD_AXIS_NEGATIVE && control.kind() != ControlKind::GAMEPAD_AXIS_POSITIVE) {
        return std::nullopt;
    }

    switch (static_cast<GamepadAxis>(control.code())) {
    case GamepadAxis::LEFT_X:
    case GamepadAxis::LEFT_Y:
        return StickPointerOptions{.x_axis = GamepadAxis::LEFT_X, .y_axis = GamepadAxis::LEFT_Y};
    case GamepadAxis::RIGHT_X:
    case GamepadAxis::RIGHT_Y:
        return StickPointerOptions{.x_axis = GamepadAxis::RIGHT_X, .y_axis = GamepadAxis::RIGHT_Y};
    default:
        return std::nullopt;
    }
}

PointerMotion StickPointer::advance(Devices& devices, std::int64_t elapsed_us) {
    const PointerMotion moved = motion(devices, elapsed_us);
    devices.steer(moved);
    return moved;
}

PointerMotion StickPointer::motion(const Devices& devices, std::int64_t elapsed_us) {
    const std::int64_t x = devices.axis(options_.x_axis);
    const std::int64_t y = devices.axis(options_.y_axis);
    const std::int64_t length = whole_root((x * x) + (y * y));
    const std::int64_t dead_zone = std::clamp<std::int64_t>(options_.dead_zone, 0, EDGE - 1);

    if (length <= dead_zone) {
        reset();
        return {};
    }

    // The push past the dead zone, as a share of the way to the edge, squared.
    const std::int64_t push = std::min(length, EDGE) - dead_zone;
    const std::int64_t room = EDGE - dead_zone;
    const std::int64_t fastest = std::clamp<std::int64_t>(options_.fastest, 0, FASTEST_ALLOWED);
    const std::int64_t speed = fastest * MILLI * push * push / (room * room);  // thousandths of a pixel a second
    const std::int64_t elapsed = std::clamp<std::int64_t>(elapsed_us, 0, LONGEST_FRAME_US);

    // Thousandths of a pixel a second times microseconds: billionths.
    remainder_.x += x * speed * elapsed / length;
    remainder_.y += y * speed * elapsed / length;
    return {.dx = take_whole(remainder_.x), .dy = take_whole(remainder_.y)};
}

}  // namespace wh::controls

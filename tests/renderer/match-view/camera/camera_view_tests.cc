// SPDX-License-Identifier: GPL-3.0-or-later
// wh::renderer::match_view's camera moves: the easing toward a target, message
// 3's weight, the box fit, the map clamp, and the records as display ticks and
// frames move them.
#include <wh/renderer/match_view/camera/camera_view.hh>

#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <limits>
#include <optional>

using wh::math::Fixed;
using wh::renderer::match_view::CameraBounds;
using wh::renderer::match_view::CameraPoint;
using wh::renderer::match_view::CameraView;
using wh::renderer::match_view::FocusBox;
using wh::renderer::match_view::FocusRecords;

namespace {

constexpr std::int32_t LOWEST = std::numeric_limits<std::int32_t>::min();
constexpr std::int32_t HIGHEST = std::numeric_limits<std::int32_t>::max();

CameraPoint at(std::int32_t x, std::int32_t y) { return {.x = Fixed::from_int(x), .y = Fixed::from_int(y)}; }

FocusBox box(std::int32_t left, std::int32_t top, std::int32_t right, std::int32_t bottom) {
    return {.left = Fixed::from_int(left),
            .top = Fixed::from_int(top),
            .right = Fixed::from_int(right),
            .bottom = Fixed::from_int(bottom)};
}

}  // namespace

TEST_CASE("the camera eases toward its target's whole pixels and snaps within 0.2", "[camera]") {
    CameraPoint start = at(0, 0);
    const CameraPoint target{.x = Fixed::from_raw((100 << 16) + 0x8000), .y = Fixed::from_int(50)};
    CHECK_FALSE(wh::renderer::match_view::advance_camera(start, target, 52428));
    CHECK(start.x == Fixed::from_raw(13108 * 100));
    CHECK(start.y == Fixed::from_raw(13108 * 50));
    start = {.x = Fixed::from_raw((100 << 16) - 10000), .y = Fixed::from_raw((50 << 16) + 10000)};
    CHECK(wh::renderer::match_view::advance_camera(start, target, 52428));
    CHECK(start == at(100, 50));
    // There across but not down: not there yet.
    start = at(100, 0);
    CHECK_FALSE(wh::renderer::match_view::advance_camera(start, target, 52428));
    CHECK(start.x == Fixed::from_int(100));
}

TEST_CASE("message RENDER weighs the drawn part of a step by e to the -0.2231 of it", "[camera]") {
    CHECK(wh::renderer::match_view::drawn_part_weight(0) == 0x10000);
    CHECK(wh::renderer::match_view::drawn_part_weight(0x8000) == 58617);
    CHECK(wh::renderer::match_view::drawn_part_weight(0x10000) == 52428);
}

TEST_CASE("the target moves the least that brings the box into the view's middle", "[camera]") {
    // A view of 200 by 100 has a middle of 100 by 50 around the centre.
    CameraPoint centre = at(0, 0);
    wh::renderer::match_view::fit_camera_box(centre, 100, 50, box(10, 10, 20, 20));
    CHECK(centre == at(0, 0));
    wh::renderer::match_view::fit_camera_box(centre, 100, 50, box(60, 30, 70, 40));
    CHECK(centre == at(20, 15));
    wh::renderer::match_view::fit_camera_box(centre, 100, 50, box(-80, -40, -70, -30));
    CHECK(centre == at(-30, -15));
    // A box larger than the middle shrinks toward the centre first.
    centre = at(0, 0);
    wh::renderer::match_view::fit_camera_box(centre, 100, 50, box(-200, -10, 200, 10));
    CHECK(centre == at(0, 0));
    wh::renderer::match_view::fit_camera_box(centre, 100, 50, box(-10, -100, 10, 100));
    CHECK(centre == at(0, 0));
    // The middle saturates at the ends of the range.
    CameraPoint low{.x = Fixed::from_raw(LOWEST + 10), .y = Fixed::from_raw(LOWEST + 10)};
    wh::renderer::match_view::fit_camera_box(low, 100, 50,
                                             FocusBox{.left = Fixed::from_raw(LOWEST + 20),
                                                      .top = Fixed::from_raw(LOWEST + 20),
                                                      .right = Fixed::from_raw(LOWEST + 30),
                                                      .bottom = Fixed::from_raw(LOWEST + 30)});
    CHECK(low.x == Fixed::from_raw(LOWEST + 10));
    CameraPoint high{.x = Fixed::from_raw(HIGHEST - 10), .y = Fixed::from_raw(HIGHEST - 10)};
    wh::renderer::match_view::fit_camera_box(high, 100, 50,
                                             FocusBox{.left = Fixed::from_raw(HIGHEST - 30),
                                                      .top = Fixed::from_raw(HIGHEST - 30),
                                                      .right = Fixed::from_raw(HIGHEST - 20),
                                                      .bottom = Fixed::from_raw(HIGHEST - 20)});
    CHECK(high.y == Fixed::from_raw(HIGHEST - 10));
}

TEST_CASE("the camera keeps the view on the map, the left and top first", "[camera]") {
    const CameraBounds bounds{.view_width = 640,
                              .view_height = 480,
                              .map_left = Fixed::from_int(0),
                              .map_right = Fixed::from_int(1920),
                              .map_top = Fixed::from_int(0),
                              .floor = Fixed::from_int(696)};
    CameraPoint point = at(100, 100);
    wh::renderer::match_view::clamp_camera(point, bounds);
    CHECK(point == at(320, 240));
    point = at(1900, 690);
    wh::renderer::match_view::clamp_camera(point, bounds);
    CHECK(point == at(1600, 456));
    point = at(900, 300);
    wh::renderer::match_view::clamp_camera(point, bounds);
    CHECK(point == at(900, 300));
    // A map narrower than the view: the left side wins.
    const CameraBounds narrow{
        .view_width = 640, .view_height = 480, .map_right = Fixed::from_int(100), .floor = Fixed::from_int(100)};
    point = at(50, 50);
    wh::renderer::match_view::clamp_camera(point, narrow);
    CHECK(point == at(320, 240));
}

TEST_CASE("display ticks move the target and follow it a tick behind; frames ease toward it", "[camera]") {
    const CameraBounds bounds{.view_width = 200,
                              .view_height = 100,
                              .map_left = Fixed::from_int(-1000),
                              .map_right = Fixed::from_int(1000),
                              .map_top = Fixed::from_int(-1000),
                              .floor = Fixed::from_int(1000)};
    CameraView camera(at(0, 0));
    FocusRecords focus;
    focus.by_reason[4] = box(100, 0, 100, 0);
    camera.tick(focus, 200, 100, false);
    CHECK(camera.target() == at(50, 0));
    CHECK(camera.level() == 4);
    // Record 1 followed the last tick's target, which was the centre.
    CHECK(camera.frame(0, bounds) == at(0, 0));
    camera.tick({}, 200, 100, false);
    CHECK(camera.target() == at(50, 0));
    CHECK(camera.frame(0, bounds) == CameraPoint{.x = Fixed::from_raw(13108 * 50), .y = Fixed{}});
    // A whole step's part eases the frame's camera a fifth of the way more.
    const CameraPoint eased = camera.frame(0x10000, bounds);
    CHECK(eased.x > Fixed::from_raw(13108 * 50));
    CHECK(camera.shown() == eased);
}

TEST_CASE("the pick looks at the most wanted reason up to its level, which lapses after 50 frames", "[camera]") {
    CameraView camera(at(0, 0));
    FocusRecords focus{.frame = 100};
    focus.by_reason[13] = box(1, 1, 1, 1);
    CHECK(camera.pick(focus).value().left == Fixed::from_int(1));
    CHECK(camera.level() == 13);
    focus.by_reason[2] = box(2, 2, 2, 2);
    focus.frame = 120;
    CHECK(camera.pick(focus).value().left == Fixed::from_int(2));
    CHECK(camera.level() == 2);
    // Reason 13 is less wanted than the level now: nothing, until 50 frames
    // from the last pick.
    focus.by_reason[2].reset();
    focus.frame = 169;
    CHECK_FALSE(camera.pick(focus).has_value());
    CHECK(camera.level() == 2);
    focus.frame = 170;
    CHECK(camera.pick(focus).value().left == Fixed::from_int(1));
    CHECK(camera.level() == 13);
    // A clearing sets the level; nothing up to it is looked at.
    camera.reset_level(0);
    focus.frame = 171;
    CHECK_FALSE(camera.pick(focus).has_value());
    // A level past the reasons (14, a turn's end) looks at all fourteen.
    camera.reset_level(14);
    focus.by_reason[13].reset();
    CHECK_FALSE(camera.pick(focus).has_value());
    CHECK(camera.level() == 14);
    focus.by_reason[13] = box(1, 1, 1, 1);
    // The frames wrap as WA.exe's do.
    camera.reset_level(5);
    focus.frame = std::numeric_limits<std::int32_t>::min();
    CHECK(camera.pick(focus).has_value());
    CHECK(camera.level() == 13);
}

TEST_CASE("the set box is looked at first, from its middle", "[camera]") {
    CameraView camera(at(0, 0));
    FocusRecords focus;
    focus.set = box(300, 10, 301, 20);
    focus.by_reason[0] = box(-300, 0, -300, 0);
    camera.tick(focus, 200, 100, false);
    CHECK(camera.target() == CameraPoint{.x = Fixed::from_raw((300 << 16) + 0x8000), .y = Fixed::from_int(15)});
    CHECK(camera.level() == -1);
    // A middle of negative halves rounds toward zero.
    focus.set = box(-3, -3, 0, 0);
    camera.tick(focus, 200, 100, false);
    CHECK(camera.target() == CameraPoint{.x = Fixed::from_raw(-0x18000), .y = Fixed::from_raw(-0x18000)});
}

TEST_CASE("a hold keeps the target still and counts toward 0; the follow waits for it", "[camera]") {
    CameraView camera(at(0, 0));
    FocusRecords focus;
    focus.by_reason[0] = box(500, 0, 500, 0);
    camera.hold(2);
    camera.tick(focus, 200, 100, false);
    CHECK(camera.held() == 1);
    CHECK(camera.target() == at(0, 0));
    camera.tick(focus, 200, 100, false);
    CHECK(camera.held() == 0);
    // The last tick held: record 1 waits one more tick.
    camera.tick(focus, 200, 100, false);
    CHECK(camera.target() == at(450, 0));
    // A negative hold counts up after the target moves.
    camera.hold(-2);
    camera.tick(focus, 200, 100, false);
    CHECK(camera.held() == -1);
    // Looking freely moves nothing but the hold.
    camera.hold(1);
    camera.tick(focus, 200, 100, true);
    CHECK(camera.held() == 0);
    camera.tick(focus, 200, 100, true);
    CHECK(camera.held() == 0);
}

TEST_CASE("the pointer moves the target, saturating, and holds it for 100 ticks", "[camera]") {
    CameraView camera(at(10, 20));
    FocusRecords focus;
    focus.by_reason[0] = box(500, 0, 500, 0);
    camera.pan(3, -4);
    CHECK(camera.target() == at(13, 16));
    CHECK(camera.held() == 100);
    // Held: the focus does not take the target back.
    camera.tick(focus, 200, 100, false);
    CHECK(camera.target() == at(13, 16));
    CHECK(camera.held() == 99);
    // Each axis saturates.
    CameraView edge({.x = Fixed::from_raw(HIGHEST - 5), .y = Fixed::from_raw(LOWEST + 5)});
    edge.pan(1, -1);
    CHECK(edge.target() == CameraPoint{.x = Fixed::from_raw(HIGHEST), .y = Fixed::from_raw(LOWEST)});
}

TEST_CASE("message CAMERA_POINTER eases the frame's camera while held or stepping one frame at a time", "[camera]") {
    CameraView camera(at(0, 0));
    FocusRecords focus;
    focus.by_reason[0] = box(200, 0, 200, 0);
    camera.tick(focus, 200, 100, false);
    CHECK(camera.last_target() == camera.target());  // record 2 keeps the tick's target
    camera.ease(0, false);
    CHECK(camera.shown() == at(0, 0));
    camera.ease(0, true);
    CHECK(camera.shown() == at(150, 0));
    CHECK(camera.ticked() == at(150, 0));  // record 1 takes it
    camera.hold(1);
    camera.ease(0x8000, false);
    CHECK(camera.shown() == at(150, 0));
}

TEST_CASE("a restart in free look puts the target and record 1 back, and leaves the others", "[camera]") {
    CameraView camera(at(320, 240));
    camera.place(at(100, 50), at(90, 40));
    CHECK(camera.target() == at(100, 50));
    CHECK(camera.ticked() == at(90, 40));
    CHECK(camera.last_target() == at(320, 240));
    CHECK(camera.shown() == at(320, 240));
}

// SPDX-License-Identifier: GPL-3.0-or-later
// wh::renderer::match_view::CameraView -- the view's half of WA.exe's camera:
// how it moves toward what it looks at. Its four records are the target (0),
// the camera of the display ticks (1), the target as the last tick left it (2)
// and the frame's camera (3), all on the map's centre at first. Each display
// tick (the manager's message PRESENTATION) moves the target the least that brings the
// focus box into the middle of the view, and moves record 1 a fifth of the way
// to the last tick's target; each frame (as the frame starts, and message RENDER)
// keeps records 0, 1 and 3 on the map and eases record 3 from record 1 toward
// the target by the drawn part of a step.
//
// What it looks at is the match's (wh-sim's camera focus): the set box, else
// the box of the most wanted reason up to a level (the match keeps a box for
// each reason, and the level and when it was set). The manager's hold keeps the
// target still, and message CAMERA_POINTER eases the frame's camera toward it while it
// holds. The pointer moves the target itself (message CAMERA_POINTER) and holds it.
#pragma once

#include <wh/math/fixed.hh>

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>

namespace wh::renderer::match_view {

struct CameraPoint {
    math::Fixed x{};
    math::Fixed y{};

    friend constexpr bool operator==(const CameraPoint&, const CameraPoint&) = default;
};

// A box to look at, 16.16, its corners included.
struct FocusBox {
    math::Fixed left{};
    math::Fixed top{};
    math::Fixed right{};
    math::Fixed bottom{};
};

// The view's and the map's extent the camera keeps inside (the view's in
// pixels; the map's edges and the camera's floor in 16.16).
struct CameraBounds {
    std::int32_t view_width = 0;
    std::int32_t view_height = 0;
    math::Fixed map_left{};
    math::Fixed map_right{};
    math::Fixed map_top{};
    math::Fixed floor{};
};

// The camera's easing: `start` takes `weight` / 65536 of itself and the rest of
// `target` floored to whole pixels, each axis snapping to it within 13107 raw.
// True once both are there.
bool advance_camera(CameraPoint& start, CameraPoint target, std::int32_t weight);

// Message RENDER's weight for the drawn part of a step (16.16): e to the
// -0.2231 times the part, times 65536.
[[nodiscard]] std::int32_t drawn_part_weight(std::int32_t drawn_part);

// The focus box's pull: `centre` moves the least that brings `box` into the
// view's middle (`half_width` by `half_height` pixels around it, itself
// halved), the box first shrunk toward the centre to fit.
void fit_camera_box(CameraPoint& centre, std::int32_t half_width, std::int32_t half_height, const FocusBox& box);

// The view no further out than the map's sides and top and the camera's floor;
// the left and top win over the right and the floor.
void clamp_camera(CameraPoint& point, const CameraBounds& bounds);

inline constexpr std::size_t FOCUS_REASONS = 14;

// The match's focus as a display tick reads it: the set box, each reason's box,
// and the match's frame.
struct FocusRecords {
    std::optional<FocusBox> set{};
    std::array<std::optional<FocusBox>, FOCUS_REASONS> by_reason{};
    std::int32_t frame = 0;
};

class CameraView {
public:
    explicit CameraView(CameraPoint centre) : target_(centre), ticked_(centre), last_target_(centre), shown_(centre) {}

    // Message PRESENTATION's camera: unless the frontend looks freely or the hold is above
    // 0, the target fits the set box, its middle first, or else the picked box;
    // a hold above 0 counts down and one below counts up. While neither this
    // hold nor the last is above 0, record 1 moves a fifth of the way to the
    // last tick's target; the target is kept as this tick's.
    void tick(const FocusRecords& focus, std::int32_t view_width, std::int32_t view_height, bool free_look);

    // A clearing of the match's boxes (CameraFocusReset): the level to look up
    // to.
    void reset_level(std::int32_t level) { level_ = level; }

    // The manager's hold (CameraHold).
    void hold(std::int32_t frames) { hold_ = frames; }

    // Message CAMERA_POINTER's move (wh-controls' CameraPan): the target moves by the
    // pointer's pixels, each axis saturating, and the manager holds it there
    // for 100 display ticks.
    void pan(std::int32_t dx, std::int32_t dy);

    // A recording played again from its start while the frontend looked freely:
    // the target and record 1 where they were, the other records as they are.
    void place(CameraPoint target, CameraPoint ticked) {
        target_ = target;
        ticked_ = ticked;
    }

    // Message CAMERA_POINTER's camera: while the hold is above 0, or while the engine
    // steps one frame at a time (`stepping`), record 3 eases toward the target
    // by `weight` and record 1 takes it.
    void ease(std::int32_t weight, bool stepping);
    // After 50 frames on a level (or at none) the level goes back to 13; the
    // first reason up to it with a box is looked at, and its number becomes the
    // level.
    [[nodiscard]] std::optional<FocusBox> pick(const FocusRecords& focus);

    // A frame: records 0, 1 and 3 on the map, then record 3 from record 1
    // eased toward the target by `drawn_part`. The frame's camera.
    CameraPoint frame(std::int32_t drawn_part, const CameraBounds& bounds);

    [[nodiscard]] CameraPoint target() const { return target_; }

    // Record 1: the camera the steps read.
    [[nodiscard]] CameraPoint ticked() const { return ticked_; }

    // Record 2: the target as the last display tick left it.
    [[nodiscard]] CameraPoint last_target() const { return last_target_; }

    [[nodiscard]] CameraPoint shown() const { return shown_; }

    [[nodiscard]] std::int32_t level() const { return level_; }

    [[nodiscard]] std::int32_t held() const { return hold_; }

private:
    CameraPoint target_;       // record 0
    CameraPoint ticked_;       // record 1
    CameraPoint last_target_;  // record 2
    CameraPoint shown_;        // record 3
    std::int32_t level_ = -1;
    std::int32_t stamp_ = 0;
    std::int32_t hold_ = 0;
    std::int32_t last_hold_ = 0;
};

}  // namespace wh::renderer::match_view

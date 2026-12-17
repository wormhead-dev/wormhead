// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/renderer/resolve/drain.hh>

#include <list/record_constants.hh>
#include <resolve/projection.hh>

#include <wh/renderer/resolve/sort_records.hh>

#include <algorithm>
#include <cstdint>
#include <limits>
#include <numeric>
#include <optional>
#include <ranges>
#include <span>
#include <variant>
#include <vector>

namespace wh::renderer {

namespace {

using math::Fixed;

// FillRect's unbounded edges: a corner the record holds as one of these stays
// at the end of the range instead of being projected.
constexpr std::int32_t UNBOUNDED_LOW = std::numeric_limits<std::int32_t>::min();
constexpr std::int32_t UNBOUNDED_HIGH_RECORD = 0x7FFF0000;
constexpr std::int32_t UNBOUNDED_HIGH = std::numeric_limits<std::int32_t>::max();

// One record's calls into `calls`; the error is the fault WA.exe stops on.
// Records whose pusher puts them at depth 0 are projected with depth 0's
// factor, which is never refused and never faults.
class RecordDrain {
public:
    RecordDrain(const Camera& camera, std::vector<driver::Call>& calls) : camera_(camera), calls_(calls) {}

    // Both corners at the record's depth, which the pusher rounded.
    std::expected<void, DrainError> operator()(const FillArea& record) const {
        const std::optional<Fixed> factor = whole_depth_factor(record.depth);
        if (!factor) {
            return {};
        }

        const ViewPoint top_left = project_scaled(camera_, record.left, record.top, *factor);
        const ViewPoint bottom_right = project_scaled(camera_, record.right, record.bottom, *factor);
        const auto edge = [](Fixed held, Fixed projected, std::int32_t sentinel, std::int32_t pinned) {
            return held.raw() == sentinel ? pinned >> 16 : projected.whole();
        };
        calls_.emplace_back(
            driver::FillRect{.left = edge(record.left, top_left.x, UNBOUNDED_LOW, UNBOUNDED_LOW),
                             .top = edge(record.top, top_left.y, UNBOUNDED_LOW, UNBOUNDED_LOW),
                             .right = edge(record.right, bottom_right.x, UNBOUNDED_HIGH_RECORD, UNBOUNDED_HIGH),
                             .bottom = edge(record.bottom, bottom_right.y, UNBOUNDED_HIGH_RECORD, UNBOUNDED_HIGH),
                             .colour = record.colour});
        return {};
    }

    std::expected<void, DrainError> operator()(const ScreenImage& record) const {
        calls_.emplace_back(driver::DrawImage{.x = record.x,
                                              .y = record.y,
                                              .image = record.image,
                                              .source_left = 0,
                                              .source_top = record.source_top,
                                              .source_right = record.source_right,
                                              .source_bottom = record.source_bottom,
                                              .blit_flags = record.blit_flags});
        return {};
    }

    // The pusher's override flags are always zero and its depth 0.
    std::expected<void, DrainError> operator()(const WorldImage& record) const {
        const ViewPoint at = project_scaled(camera_, record.x, record.y, DEPTH_ZERO_FACTOR);
        calls_.emplace_back(driver::DrawImage{.x = at.x,
                                              .y = at.y,
                                              .image = record.image,
                                              .source_left = 0,
                                              .source_top = 0,
                                              .source_right = record.source_right,
                                              .source_bottom = record.source_bottom,
                                              .blit_flags = record.blit_flags});
        return {};
    }

    std::expected<void, DrainError> operator()(const ScreenSprite& record) const {
        draw_sprite({record.x, record.y}, record.sprite, record.phase);
        return {};
    }

    std::expected<void, DrainError> operator()(const WorldSprite& record) const {
        draw_sprite(project_to_view(camera_, record.x, record.y), record.sprite, record.phase);
        return {};
    }

    // Depth 0, and with any flag also the override depth the pusher rounded.
    std::expected<void, DrainError> operator()(const LayerSprite& record) const {
        if (record.projection == 0) {
            draw_sprite(project_scaled(camera_, record.x, record.y, DEPTH_ZERO_FACTOR), record.sprite, record.phase);
            return {};
        }

        const std::optional<Fixed> override_factor = whole_depth_factor(record.override_depth);
        if (!override_factor) {
            return {};
        }

        const auto projection = (record.projection & LayerSprite::PARALLAX) != 0 ? &project_parallax : &project_scaled;
        ViewPoint at = projection(camera_, record.x, record.y, DEPTH_ZERO_FACTOR);
        const ViewPoint at_override = projection(camera_, record.x, record.y, *override_factor);
        if ((record.projection & LayerSprite::OVERRIDE_X) != 0) {
            at.x = at_override.x;
        }

        if ((record.projection & LayerSprite::OVERRIDE_Y) != 0) {
            at.y = at_override.y;
        }

        draw_sprite(at, record.sprite, record.phase);
        return {};
    }

    std::expected<void, DrainError> operator()(const Polyline& record) const {
        return segments(record.vertices, [&](ViewPoint from, ViewPoint to) {
            calls_.emplace_back(
                driver::DrawLine{.x0 = from.x, .y0 = from.y, .x1 = to.x, .y1 = to.y, .colour = record.colour});
        });
    }

    std::expected<void, DrainError> operator()(const TwoColourPolyline& record) const {
        return segments(record.vertices, [&](ViewPoint from, ViewPoint to) {
            calls_.emplace_back(driver::DrawTwoColourLine{.x0 = from.x,
                                                          .y0 = from.y,
                                                          .x1 = to.x,
                                                          .y1 = to.y,
                                                          .colour_a = record.colour_a,
                                                          .colour_b = record.colour_b});
        });
    }

    // Both pushers write depth 0.
    std::expected<void, DrainError> operator()(const OutlinedDot& record) const {
        const ViewPoint at = project_scaled(camera_, record.x, record.y, DEPTH_ZERO_FACTOR);
        calls_.emplace_back(driver::DrawOutlinedDot{.x = at.x.whole(),
                                                    .y = at.y.whole(),
                                                    .fill_colour = record.fill_colour,
                                                    .outline_colour = record.outline_colour});
        return {};
    }

    // Projected from world x 0 at a depth the pusher stores with its fraction;
    // the strips' own x is 0 when they are anchored to the screen.
    std::expected<void, DrainError> operator()(const TiledBackground& record) const {
        const auto factor = depth_factor(record.depth);
        if (!factor) {
            return std::unexpected(factor.error());
        }

        if (*factor) {
            const ViewPoint at = project_scaled(camera_, Fixed{}, TILED_BACKGROUND_Y, **factor);
            calls_.emplace_back(driver::BlitTiledBackground{
                .x = record.screen_anchored ? 0 : at.x.whole(), .y = at.y.whole(), .image = record.image});
        }

        return {};
    }

    // The pusher's override flags are always zero and its depth 0.
    std::expected<void, DrainError> operator()(const Landscape& record) const {
        const ViewPoint at = project_scaled(camera_, record.x, record.y, DEPTH_ZERO_FACTOR);
        calls_.emplace_back(
            driver::BlitLandscape{.x = at.x, .y = at.y, .max_height = record.max_height, .mode = LANDSCAPE_MODE});
        return {};
    }

private:
    void draw_sprite(ViewPoint at, std::uint32_t sprite, std::int32_t phase) const {
        calls_.emplace_back(driver::DrawSprite{.x = at.x, .y = at.y, .sprite = sprite, .phase = phase});
    }

    // Cases 8 and 9: a segment from each projected vertex to the next, until
    // a projection is refused. A polyline of fewer than two vertices draws
    // nothing (WA.exe still projects the first vertex a polyline of none does
    // not hold, which changes no call).
    template <typename Draw>
    std::expected<void, DrainError> segments(std::span<const PolylineVertex> vertices, Draw draw) const {
        std::optional<ViewPoint> from;

        for (const PolylineVertex& vertex : vertices) {
            const auto factor = depth_factor(vertex.depth);
            if (!factor) {
                return std::unexpected(factor.error());
            }

            if (!*factor) {
                break;
            }

            const ViewPoint to = project_scaled(camera_, vertex.x, vertex.y, **factor);

            if (from) {
                draw(*from, to);
            }

            from = to;
        }

        return {};
    }

    const Camera& camera_;
    std::vector<driver::Call>& calls_;
};

}  // namespace

std::expected<std::vector<driver::Call>, DrainError> drain(const DrawList& list, const Camera& camera,
                                                           std::vector<SortKey>* call_keys,
                                                           std::vector<RecordType>* call_types,
                                                           std::vector<std::uint8_t>* call_readable) {
    const std::span<const Record> records = list.records();
    std::vector<SortKey> keys(records.size());
    std::ranges::transform(records, keys.begin(), [](const Record& record) { return sort_key(record); });
    std::vector<std::size_t> order(records.size());
    std::ranges::iota(order, std::size_t{0});
    sort_records(order, keys);

    std::vector<driver::Call> calls;

    if (call_keys != nullptr) {
        call_keys->clear();
    }

    if (call_types != nullptr) {
        call_types->clear();
    }

    if (call_readable != nullptr) {
        call_readable->clear();
    }

    const RecordDrain record_drain(camera, calls);

    for (const std::size_t index : order | std::views::reverse) {
        const std::expected<void, DrainError> drained = std::visit(record_drain, records[index]);
        if (!drained) {
            return std::unexpected(drained.error());
        }

        if (call_keys != nullptr) {
            call_keys->resize(calls.size(), keys[index]);
        }

        if (call_types != nullptr) {
            call_types->resize(calls.size(), record_type(records[index]));
        }

        if (call_readable != nullptr) {
            call_readable->resize(calls.size(), list.readable()[index]);
        }
    }

    return calls;
}

}  // namespace wh::renderer

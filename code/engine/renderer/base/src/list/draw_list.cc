// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/renderer/list/draw_list.hh>

#include <list/record_constants.hh>

#include <cstdint>
#include <variant>

namespace wh::renderer {

namespace {

math::Fixed whole_pixels(math::Fixed value) {
    return math::Fixed::from_raw(
        static_cast<std::int32_t>(static_cast<std::uint32_t>(value.raw()) & WHOLE_PIXELS_MASK));
}

// What each pusher stores: the positions it rounds, rounded; the rest as given.
Record rounded(FillArea record) {
    record.left = whole_pixels(record.left);
    record.top = whole_pixels(record.top);
    record.right = whole_pixels(record.right);
    record.bottom = whole_pixels(record.bottom);
    record.depth = whole_pixels(record.depth);
    return record;
}

template <typename Positioned>
Record rounded_position(Positioned record) {
    record.x = whole_pixels(record.x);
    record.y = whole_pixels(record.y);
    return record;
}

Record rounded(const ScreenImage& record) { return rounded_position(record); }

Record rounded(const WorldImage& record) { return rounded_position(record); }

Record rounded(const ScreenSprite& record) { return rounded_position(record); }

Record rounded(const WorldSprite& record) { return rounded_position(record); }

Record rounded(const Landscape& record) { return rounded_position(record); }

Record rounded(LayerSprite record) {
    record.x = whole_pixels(record.x);
    record.y = whole_pixels(record.y);
    record.override_depth = whole_pixels(record.override_depth);
    return record;
}

// The polylines copy their vertices, the dot and the sky strips store theirs whole.
Record rounded(const Polyline& record) { return record; }

Record rounded(const TwoColourPolyline& record) { return record; }

Record rounded(const OutlinedDot& record) { return record; }

Record rounded(const TiledBackground& record) { return record; }

}  // namespace

bool DrawList::push(const Record& record, bool readable) {
    if (records_.size() >= MAX_RECORDS) {
        return false;
    }

    const std::int64_t remaining = free_bytes_ - record_size(record);
    if (remaining < 0) {
        return false;
    }

    free_bytes_ = static_cast<std::int32_t>(remaining);
    records_.push_back(std::visit([](const auto& alternative) { return rounded(alternative); }, record));
    readable_.push_back(readable ? std::uint8_t{1} : std::uint8_t{0});
    return true;
}

void DrawList::clear() {
    records_.clear();
    readable_.clear();
    free_bytes_ = POOL_BYTES;
}

}  // namespace wh::renderer

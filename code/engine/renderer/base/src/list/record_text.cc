// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/renderer/list/record_text.hh>

#include <wh/renderer/frame/indexed_frame.hh>

#include <cstddef>
#include <cstdint>
#include <format>
#include <string_view>
#include <utility>
#include <variant>

namespace wh::renderer {

namespace {

std::string hex(std::int32_t value) { return std::format("{:08x}", static_cast<std::uint32_t>(value)); }

std::string hex(std::uint32_t value) { return std::format("{:08x}", value); }

std::string fixed(math::Fixed value) { return hex(value.raw()); }

std::string image(ImageId id) { return hex(std::to_underlying(id)); }

std::string vertices(const std::vector<PolylineVertex>& corners) {
    std::string text;

    for (const PolylineVertex& corner : corners) {
        text += std::format(" {},{},{}", fixed(corner.x), fixed(corner.y), fixed(corner.depth));
    }

    return text;
}

std::string fields(const FillArea& fill) {
    return std::format("colour={} left={} top={} right={} bottom={} depth={}", fill.colour, fixed(fill.left),
                       fixed(fill.top), fixed(fill.right), fixed(fill.bottom), fixed(fill.depth));
}

std::string fields(const ScreenImage& shown) {
    return std::format("x={} y={} image={} source={},{},{} flags={}", fixed(shown.x), fixed(shown.y),
                       image(shown.image), shown.source_top, shown.source_right, shown.source_bottom,
                       hex(shown.blit_flags));
}

std::string fields(const WorldImage& shown) {
    return std::format("x={} y={} image={} source={},{} flags={}", fixed(shown.x), fixed(shown.y), image(shown.image),
                       shown.source_right, shown.source_bottom, hex(shown.blit_flags));
}

std::string fields(const ScreenSprite& sprite) {
    return std::format("x={} y={} sprite={} phase={}", fixed(sprite.x), fixed(sprite.y), hex(sprite.sprite),
                       hex(sprite.phase));
}

std::string fields(const WorldSprite& sprite) {
    return std::format("x={} y={} sprite={} phase={}", fixed(sprite.x), fixed(sprite.y), hex(sprite.sprite),
                       hex(sprite.phase));
}

std::string fields(const LayerSprite& sprite) {
    return std::format("x={} y={} sprite={} phase={} projection={} depth={}", fixed(sprite.x), fixed(sprite.y),
                       hex(sprite.sprite), hex(sprite.phase), sprite.projection, fixed(sprite.override_depth));
}

std::string fields(const Polyline& line) {
    return std::format("colour={} vertices={}{}", line.colour, line.vertices.size(), vertices(line.vertices));
}

std::string fields(const TwoColourPolyline& line) {
    return std::format("colours={},{} vertices={}{}", line.colour_a, line.colour_b, line.vertices.size(),
                       vertices(line.vertices));
}

std::string fields(const OutlinedDot& dot) {
    return std::format("x={} y={} fill={} outline={}", fixed(dot.x), fixed(dot.y), dot.fill_colour, dot.outline_colour);
}

std::string fields(const TiledBackground& tiles) {
    return std::format("depth={} image={} anchored={}", fixed(tiles.depth), image(tiles.image),
                       tiles.screen_anchored ? 1 : 0);
}

std::string fields(const Landscape& land) {
    return std::format("x={} y={} height={}", fixed(land.x), fixed(land.y), land.max_height);
}

// A record's fields as queue_hashes takes them: one word each, in its
// line's order, its pictures' numbers left out.
void add(LaneHash& hash, math::Fixed value) { hash.add(static_cast<std::uint32_t>(value.raw())); }

void add(LaneHash& hash, std::int32_t value) { hash.add(static_cast<std::uint32_t>(value)); }

void add(LaneHash& hash, std::uint32_t value) { hash.add(value); }

template <typename... Fields>
void add_all(LaneHash& hash, const Fields&... fields) {
    (add(hash, fields), ...);
}

void add_vertices(LaneHash& hash, const std::vector<PolylineVertex>& corners) {
    add(hash, static_cast<std::uint32_t>(corners.size()));

    for (const PolylineVertex& corner : corners) {
        add_all(hash, corner.x, corner.y, corner.depth);
    }
}

void add_fields(LaneHash& hash, const FillArea& fill) {
    add_all(hash, fill.colour, fill.left, fill.top, fill.right, fill.bottom, fill.depth);
}

void add_fields(LaneHash& hash, const ScreenImage& shown) {
    add_all(hash, shown.x, shown.y, shown.source_top, shown.source_right, shown.source_bottom, shown.blit_flags);
}

void add_fields(LaneHash& hash, const WorldImage& shown) {
    add_all(hash, shown.x, shown.y, shown.source_right, shown.source_bottom, shown.blit_flags);
}

void add_fields(LaneHash& hash, const ScreenSprite& sprite) {
    add_all(hash, sprite.x, sprite.y, sprite.sprite, sprite.phase);
}

void add_fields(LaneHash& hash, const WorldSprite& sprite) {
    add_all(hash, sprite.x, sprite.y, sprite.sprite, sprite.phase);
}

void add_fields(LaneHash& hash, const LayerSprite& sprite) {
    add_all(hash, sprite.x, sprite.y, sprite.sprite, sprite.phase, sprite.projection, sprite.override_depth);
}

void add_fields(LaneHash& hash, const Polyline& line) {
    add(hash, line.colour);
    add_vertices(hash, line.vertices);
}

void add_fields(LaneHash& hash, const TwoColourPolyline& line) {
    add_all(hash, line.colour_a, line.colour_b);
    add_vertices(hash, line.vertices);
}

void add_fields(LaneHash& hash, const OutlinedDot& dot) {
    add_all(hash, dot.x, dot.y, dot.fill_colour, dot.outline_colour);
}

void add_fields(LaneHash& hash, const TiledBackground& tiles) {
    add_all(hash, tiles.depth, static_cast<std::uint32_t>(tiles.screen_anchored ? 1 : 0));
}

void add_fields(LaneHash& hash, const Landscape& land) { add_all(hash, land.x, land.y, land.max_height); }

}  // namespace

std::string record_text(const Record& record) {
    const std::string body = std::visit([](const auto& kind) { return fields(kind); }, record);
    return std::format("{:x}\t{}\t{}", std::to_underlying(record_type(record)),
                       hex(std::to_underlying(sort_key(record))), body);
}

QueueHashes queue_hashes(std::span<const Record> records) {
    LaneHash world;
    LaneHash ui;

    for (const Record& record : records) {
        LaneHash& part = record_part(record) == RecordPart::WORLD ? world : ui;
        add_all(part, std::to_underlying(record_type(record)), std::to_underlying(sort_key(record)));
        std::visit([&](const auto& kind) { add_fields(part, kind); }, record);
    }

    return {.world = world.value(), .ui = ui.value()};
}

std::string records_text(std::span<const Record> records) {
    std::string text;

    for (std::size_t index = 0; index < records.size(); ++index) {
        text += std::format("{}\t{}\n", index, record_text(records[index]));
    }

    return text;
}

}  // namespace wh::renderer

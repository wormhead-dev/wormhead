// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/renderer/list/record.hh>

#include <list/record_constants.hh>

#include <cstdint>
#include <variant>

namespace wh::renderer {

namespace {

constexpr std::int64_t VERTEX_BYTES = 12;

struct RecordFacts {
    RecordType type;
    SortKey key;
    std::int64_t size;
    RecordPart part;
};

constexpr RecordPart WORLD = RecordPart::WORLD;
constexpr RecordPart UI = RecordPart::UI;

RecordFacts facts(const FillArea& record) { return {RecordType::FILL_AREA, record.key, 32, WORLD}; }

RecordFacts facts(const ScreenImage& record) { return {RecordType::SCREEN_IMAGE, record.key, 40, UI}; }

RecordFacts facts(const WorldImage& record) { return {RecordType::WORLD_IMAGE, record.key, 52, UI}; }

RecordFacts facts(const ScreenSprite& record) { return {RecordType::SCREEN_SPRITE, record.key, 24, UI}; }

RecordFacts facts(const WorldSprite& record) { return {RecordType::WORLD_SPRITE, record.key, 24, WORLD}; }

RecordFacts facts(const LayerSprite& record) { return {RecordType::LAYER_SPRITE, record.key, 36, WORLD}; }

RecordFacts facts(const Polyline& record) {
    return {RecordType::POLYLINE, POLYLINE_KEY, 28 + (VERTEX_BYTES * static_cast<std::int64_t>(record.vertices.size())),
            UI};
}

RecordFacts facts(const TwoColourPolyline& record) {
    return {RecordType::TWO_COLOUR_POLYLINE, POLYLINE_KEY,
            32 + (VERTEX_BYTES * static_cast<std::int64_t>(record.vertices.size())), UI};
}

RecordFacts facts(const OutlinedDot& record) { return {RecordType::OUTLINED_DOT, record.key, 28, UI}; }

RecordFacts facts(const TiledBackground&) { return {RecordType::TILED_BACKGROUND, TILED_BACKGROUND_KEY, 24, WORLD}; }

RecordFacts facts(const Landscape&) { return {RecordType::LANDSCAPE, LANDSCAPE_KEY, 36, WORLD}; }

RecordFacts facts_of(const Record& record) {
    return std::visit([](const auto& alternative) { return facts(alternative); }, record);
}

}  // namespace

RecordType record_type(const Record& record) { return facts_of(record).type; }

SortKey sort_key(const Record& record) { return facts_of(record).key; }

std::int64_t record_size(const Record& record) { return facts_of(record).size; }

RecordPart record_part(const Record& record) { return facts_of(record).part; }

}  // namespace wh::renderer

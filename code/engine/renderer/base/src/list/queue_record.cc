// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/renderer/list/queue_record.hh>

#include <list/record_constants.hh>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstring>
#include <utility>
#include <variant>
#include <vector>

namespace wh::renderer {

namespace {

using math::Fixed;

constexpr std::size_t WORD_BYTES = 4;
constexpr std::size_t VERTEX_WORDS = 3;
constexpr std::uint32_t FRACTION_MASK = 0xFFFF;

// The record's words, as the pusher wrote them.
class Words {
public:
    explicit Words(std::span<const std::uint8_t> bytes) : bytes_(bytes) {}

    [[nodiscard]] std::size_t count() const { return bytes_.size() / WORD_BYTES; }

    [[nodiscard]] std::int32_t at(std::size_t index) const {
        std::int32_t value = 0;
        std::memcpy(&value, bytes_.subspan(index * WORD_BYTES, sizeof(value)).data(), sizeof(value));
        return value;
    }

    [[nodiscard]] Fixed fixed(std::size_t index) const { return Fixed::from_raw(at(index)); }

    [[nodiscard]] SortKey key() const { return SortKey{at(1)}; }

    [[nodiscard]] std::uint8_t byte(std::size_t offset) const { return bytes_[offset]; }

private:
    std::span<const std::uint8_t> bytes_;
};

// A word the pusher writes itself: (word & mask) == value. A constant has
// the whole word masked; a position or depth rounded down to whole pixels
// has its fraction masked and 0 for value.
struct Rule {
    std::size_t word = 0;
    std::uint32_t mask = 0;
    std::uint32_t value = 0;
};

constexpr std::uint32_t WHOLE_WORD = 0xFFFFFFFF;

consteval Rule rounded(std::size_t word) { return {.word = word, .mask = FRACTION_MASK, .value = 0}; }

consteval Rule zero(std::size_t word) { return {.word = word, .mask = WHOLE_WORD, .value = 0}; }

consteval Rule constant(std::size_t word, std::int32_t value) {
    return {.word = word, .mask = WHOLE_WORD, .value = static_cast<std::uint32_t>(value)};
}

bool follows(const Words& words, const Rule& rule) {
    return (static_cast<std::uint32_t>(words.at(rule.word)) & rule.mask) == rule.value;
}

std::vector<PolylineVertex> vertices(const Words& words, std::size_t first, std::size_t count) {
    std::vector<PolylineVertex> read(count);

    for (std::size_t index = 0; index < count; ++index) {
        const std::size_t word = first + (index * VERTEX_WORDS);
        read[index] = {words.fixed(word), words.fixed(word + 1), words.fixed(word + 2)};
    }

    return read;
}

std::size_t vertex_count(const Words& words) { return static_cast<std::size_t>(words.at(2)); }

ImageId image(const Words& words, std::size_t word) { return ImageId{static_cast<std::uint32_t>(words.at(word))}; }

std::uint32_t unsigned_word(const Words& words, std::size_t word) { return static_cast<std::uint32_t>(words.at(word)); }

// Each type's words before any vertices, the words its pusher writes itself,
// whether it carries vertices (their count at +8), and how it reads.
struct Layout {
    RecordType type;
    std::size_t words;
    std::vector<Rule> rules;
    bool has_vertices;
    Record (*read)(const Words&);
};

const std::array<Layout, 11>& layouts() {
    // The sky strips' pusher writes its anchored flag as one byte.
    constexpr std::size_t ANCHORED_BYTE = 20;
    static const std::array<Layout, 11> ALL{{
        {RecordType::FILL_AREA,
         8,
         {rounded(3), rounded(4), rounded(5), rounded(6), rounded(7)},
         false,
         [](const Words& words) -> Record {
             return FillArea{words.key(),    words.at(2),    words.fixed(3), words.fixed(4),
                             words.fixed(5), words.fixed(6), words.fixed(7)};
         }},
        {RecordType::SCREEN_IMAGE,
         10,
         {rounded(2), rounded(3), zero(5)},
         false,
         [](const Words& words) -> Record {
             return ScreenImage{words.key(), words.fixed(2), words.fixed(3), image(words, 4),
                                words.at(6), words.at(7),    words.at(8),    unsigned_word(words, 9)};
         }},
        {RecordType::WORLD_IMAGE,
         13,
         {zero(2), rounded(3), rounded(4), zero(5), zero(8), zero(9)},
         false,
         [](const Words& words) -> Record {
             return WorldImage{words.key(),  words.fixed(3), words.fixed(4),          image(words, 7),
                               words.at(10), words.at(11),   unsigned_word(words, 12)};
         }},
        {RecordType::SCREEN_SPRITE,
         6,
         {rounded(2), rounded(3)},
         false,
         [](const Words& words) -> Record {
             return ScreenSprite{words.key(), words.fixed(2), words.fixed(3), unsigned_word(words, 4), words.at(5)};
         }},
        {RecordType::WORLD_SPRITE,
         6,
         {rounded(2), rounded(3)},
         false,
         [](const Words& words) -> Record {
             return WorldSprite{words.key(), words.fixed(2), words.fixed(3), unsigned_word(words, 4), words.at(5)};
         }},
        {RecordType::LAYER_SPRITE,
         9,
         {rounded(3), rounded(4), zero(5), rounded(6)},
         false,
         [](const Words& words) -> Record {
             return LayerSprite{words.key(),    unsigned_word(words, 2), words.fixed(3), words.fixed(4),
                                words.fixed(6), unsigned_word(words, 7), words.at(8)};
         }},
        {RecordType::POLYLINE,
         4,
         {constant(1, std::to_underlying(POLYLINE_KEY))},
         true,
         [](const Words& words) -> Record { return Polyline{words.at(3), vertices(words, 4, vertex_count(words))}; }},
        {RecordType::TWO_COLOUR_POLYLINE,
         5,
         {constant(1, std::to_underlying(POLYLINE_KEY))},
         true,
         [](const Words& words) -> Record {
             return TwoColourPolyline{words.at(3), words.at(4), vertices(words, 5, vertex_count(words))};
         }},
        {RecordType::OUTLINED_DOT,
         7,
         {zero(6)},
         false,
         [](const Words& words) -> Record {
             return OutlinedDot{words.key(), words.at(2), words.at(3), words.fixed(4), words.fixed(5)};
         }},
        {RecordType::TILED_BACKGROUND,
         6,
         {constant(1, std::to_underlying(TILED_BACKGROUND_KEY)), constant(2, TILED_BACKGROUND_Y.raw())},
         false,
         [](const Words& words) -> Record {
             return TiledBackground{words.fixed(3), image(words, 4), words.byte(ANCHORED_BYTE) != 0};
         }},
        {RecordType::LANDSCAPE,
         9,
         {constant(1, std::to_underlying(LANDSCAPE_KEY)), zero(2), rounded(3), rounded(4), zero(5),
          constant(8, static_cast<std::int32_t>(LANDSCAPE_MODE))},
         false,
         [](const Words& words) -> Record { return Landscape{words.fixed(3), words.fixed(4), words.at(7)}; }},
    }};
    return ALL;
}

// A record's words as its pusher writes them.
class WordWriter {
public:
    explicit WordWriter(std::size_t bytes) : words_(bytes / WORD_BYTES, 0) {}

    void put(std::size_t index, std::int32_t value) { words_[index] = value; }

    void put(std::size_t index, Fixed value) { words_[index] = value.raw(); }

    void put(std::size_t index, std::uint32_t value) { words_[index] = static_cast<std::int32_t>(value); }

    void put(std::size_t index, ImageId value) { put(index, std::to_underlying(value)); }

    void put_vertices(std::size_t first, const std::vector<PolylineVertex>& vertices) {
        put(2, static_cast<std::int32_t>(vertices.size()));

        for (std::size_t index = 0; index < vertices.size(); ++index) {
            const std::size_t word = first + (index * VERTEX_WORDS);
            put(word, vertices[index].x);
            put(word + 1, vertices[index].y);
            put(word + 2, vertices[index].depth);
        }
    }

    [[nodiscard]] std::vector<std::uint8_t> bytes() const {
        std::vector<std::uint8_t> out(words_.size() * WORD_BYTES);
        std::memcpy(out.data(), words_.data(), out.size());
        return out;
    }

private:
    std::vector<std::int32_t> words_;
};

void write(WordWriter& out, const FillArea& record) {
    out.put(2, record.colour);
    out.put(3, record.left);
    out.put(4, record.top);
    out.put(5, record.right);
    out.put(6, record.bottom);
    out.put(7, record.depth);
}

void write(WordWriter& out, const ScreenImage& record) {
    out.put(2, record.x);
    out.put(3, record.y);
    out.put(4, record.image);
    out.put(6, record.source_top);
    out.put(7, record.source_right);
    out.put(8, record.source_bottom);
    out.put(9, record.blit_flags);
}

void write(WordWriter& out, const WorldImage& record) {
    out.put(3, record.x);
    out.put(4, record.y);
    out.put(7, record.image);
    out.put(10, record.source_right);
    out.put(11, record.source_bottom);
    out.put(12, record.blit_flags);
}

void write(WordWriter& out, const ScreenSprite& record) {
    out.put(2, record.x);
    out.put(3, record.y);
    out.put(4, record.sprite);
    out.put(5, record.phase);
}

void write(WordWriter& out, const WorldSprite& record) {
    out.put(2, record.x);
    out.put(3, record.y);
    out.put(4, record.sprite);
    out.put(5, record.phase);
}

void write(WordWriter& out, const LayerSprite& record) {
    out.put(2, record.projection);
    out.put(3, record.x);
    out.put(4, record.y);
    out.put(6, record.override_depth);
    out.put(7, record.sprite);
    out.put(8, record.phase);
}

void write(WordWriter& out, const Polyline& record) {
    out.put(3, record.colour);
    out.put_vertices(4, record.vertices);
}

void write(WordWriter& out, const TwoColourPolyline& record) {
    out.put(3, record.colour_a);
    out.put(4, record.colour_b);
    out.put_vertices(5, record.vertices);
}

void write(WordWriter& out, const OutlinedDot& record) {
    out.put(2, record.fill_colour);
    out.put(3, record.outline_colour);
    out.put(4, record.x);
    out.put(5, record.y);
}

void write(WordWriter& out, const TiledBackground& record) {
    // The sky strips' pusher writes its last field as one byte.
    constexpr std::size_t ANCHORED_WORD = 5;
    out.put(2, TILED_BACKGROUND_Y);
    out.put(3, record.depth);
    out.put(4, record.image);
    out.put(ANCHORED_WORD, record.screen_anchored ? 1 : 0);
}

void write(WordWriter& out, const Landscape& record) {
    constexpr std::size_t MODE_WORD = 8;
    out.put(3, record.x);
    out.put(4, record.y);
    out.put(7, record.max_height);
    out.put(MODE_WORD, LANDSCAPE_MODE);
}

}  // namespace

std::vector<std::uint8_t> write_queue_record(const Record& record) {
    WordWriter out(static_cast<std::size_t>(record_size(record)));
    out.put(0, std::to_underlying(record_type(record)));
    out.put(1, std::to_underlying(sort_key(record)));
    std::visit([&](const auto& alternative) { write(out, alternative); }, record);
    return out.bytes();
}

std::expected<Record, QueueRecordError> read_queue_record(std::span<const std::uint8_t> bytes) {
    const Words words(bytes);
    if (words.count() == 0) {
        return std::unexpected(QueueRecordError::TRUNCATED);
    }

    const auto layout =
        std::ranges::find(layouts(), words.at(0), [](const Layout& known) { return std::to_underlying(known.type); });
    if (layout == layouts().end()) {
        return std::unexpected(QueueRecordError::UNKNOWN_TYPE);
    }

    if (words.count() < layout->words) {
        return std::unexpected(QueueRecordError::TRUNCATED);
    }

    if (!std::ranges::all_of(layout->rules, [&](const Rule& rule) { return follows(words, rule); })) {
        return std::unexpected(QueueRecordError::NOT_AS_PUSHED);
    }

    if (layout->has_vertices) {
        const std::int32_t count = words.at(2);
        if (count < 0) {
            return std::unexpected(QueueRecordError::NOT_AS_PUSHED);
        }

        const std::uint64_t needed = layout->words + (static_cast<std::uint64_t>(count) * VERTEX_WORDS);
        if (words.count() < needed) {
            return std::unexpected(QueueRecordError::TRUNCATED);
        }
    }

    return layout->read(words);
}

}  // namespace wh::renderer

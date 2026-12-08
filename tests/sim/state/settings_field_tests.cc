// SPDX-License-Identifier: GPL-3.0-or-later
// wh::sim::settings_fields(): the table of the settings block's named fields
// and masks, as reports and comparisons walk it.
#include <wh/sim/state/settings_block.hh>
#include <wh/sim/state/settings_field.hh>

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <set>
#include <span>
#include <string_view>
#include <tuple>
#include <utility>
#include <vector>

using namespace wh::sim;

namespace {

// Every element of every entry as [begin, end) in the block.
struct Range {
    std::size_t begin;
    std::size_t end;
    bool mask;
};

std::vector<Range> element_ranges() {
    std::vector<Range> ranges;

    for (const SettingsField& field : settings_fields()) {
        for (std::size_t element = 0; element < field.count; ++element) {
            ranges.push_back({.begin = field.offset + element * field.stride,
                              .end = field.offset + element * field.stride + field.size,
                              .mask = field.mask});
        }
    }

    std::ranges::sort(ranges, {}, &Range::begin);
    return ranges;
}

const SettingsField& field_named(std::string_view name) {
    const auto fields = settings_fields();
    const auto found = std::ranges::find(fields, name, &SettingsField::name);
    REQUIRE(found != fields.end());
    return *found;
}

// Bytes all different from their neighbours and from zero. On the heap: a
// block is 56 KB, and a few of them on a debug build's stack overflow it.
std::vector<std::uint8_t> pattern() {
    std::vector<std::uint8_t> bytes(sizeof(SettingsBlock));
    for (std::size_t index = 0; index < bytes.size(); ++index) {
        bytes[index] = static_cast<std::uint8_t>(1 + (index * 89 + index / 253) % 255);
    }

    return bytes;
}

// The pattern's bytes where the table names a field (`named`), or everywhere
// else (`!named`), zeros elsewhere.
std::vector<std::uint8_t> pattern_where(bool named) {
    const std::vector<std::uint8_t> source = pattern();
    std::vector<std::uint8_t> bytes(named ? std::vector<std::uint8_t>(source.size()) : source);

    for (const Range& range : element_ranges()) {
        if (range.mask) {
            continue;
        }

        for (std::size_t index = range.begin; index < range.end; ++index) {
            bytes[index] = named ? source[index] : std::uint8_t{0};
        }
    }

    return bytes;
}

Settings settings_in(std::span<const std::uint8_t> bytes) {
    return settings_of(settings_block_of(bytes.first<sizeof(SettingsBlock)>()));
}

}  // namespace

TEST_CASE("the table is sorted, its elements do not overlap and all lie in the block", "[settings_field]") {
    const auto fields = settings_fields();
    REQUIRE_FALSE(fields.empty());
    CHECK(std::ranges::is_sorted(fields, {}, &SettingsField::offset));
    const std::vector<Range> ranges = element_ranges();
    for (std::size_t index = 0; index < ranges.size(); ++index) {
        CHECK(ranges[index].begin < ranges[index].end);
        CHECK(ranges[index].end <= sizeof(SettingsBlock));

        if (index > 0) {
            CHECK(ranges[index - 1].end <= ranges[index].begin);
        }
    }

    for (const SettingsField& field : fields) {
        INFO(field.name);
        CHECK(field.count >= 1);
        CHECK((field.count == 1) == (field.stride == 0));

        if (field.count > 1) {
            CHECK(field.size <= field.stride);
        }
    }
}

TEST_CASE("every name is given once, and every mask is past the cleared part of the block with its writer",
          "[settings_field]") {
    std::set<std::string_view> names;

    for (const SettingsField& field : settings_fields()) {
        INFO(field.name);
        CHECK(names.insert(field.name).second);
        CHECK(field.mask == !field.writer.empty());

        if (field.mask) {
            CHECK(field.offset > 0xD9DB);
        }
    }

    CHECK(std::ranges::count(settings_fields(), true, &SettingsField::mask) == 4);
}

TEST_CASE("the table's fields are at WA.exe's offsets", "[settings_field]") {
    struct Expected {
        std::string_view name;
        std::size_t offset;
        std::size_t size;
        std::size_t count;
        std::size_t stride;
    };

    const std::array<Expected, 21> expected{{
        {"participant count", 0x0, 1, 1, 0},
        {"participant build", 0x4C, 4, 13, 0x50},
        {"participant slot", 0x414, 4, 13, 4},
        {"weapon drop flags hidden", 0x44B, 1, 1, 0},
        {"roster player", 0x450, 1, 6, 0xBB8},
        {"roster worm 1 must survive", 0xEC6, 1, 6, 0xBB8},
        {"roster worm 8 must survive", 0xEC6 + 7 * 0x28, 1, 6, 0xBB8},
        {"roster worm count", 0x1004, 1, 6, 0xBB8},
        {"setup queue count", 0x4ABA, 2, 1, 0},
        {"alliance opening team", 0xD0BE, 1, 6, 0x11E},
        {"logic version", 0xD778, 4, 1, 0},
        {"max wind", 0xD77C, 2, 1, 0},
        {"sudden death health drop", 0xD93E, 2, 1, 0},
        {"indestructible border", 0xD94B, 1, 1, 0},
        {"long fuses", 0xD9D0, 1, 1, 0},
        {"local participant", 0xD9DD, 1, 1, 0},
        {"music picks", 0xDA64, 0x40, 1, 0},
        {"map name or number", 0xDAE4, 0x21, 1, 0},
        {"plays recording", 0xDB08, 1, 1, 0},
        {"build", 0xDB18, 4, 1, 0},
        {"playback path", 0xDB20, 0xE0, 1, 0},
    }};

    for (const auto& want : expected) {
        INFO(want.name);
        const SettingsField& field = field_named(want.name);
        CHECK(field.offset == want.offset);
        CHECK(field.size == want.size);
        CHECK(field.count == want.count);
        CHECK(field.stride == want.stride);
    }
}

namespace {

// The block's filler, which the table leaves out: SettingsBlock's own
// unused_<n> and those of the records it repeats. Every other byte belongs to
// a named field.
std::vector<Range> filler_ranges() {
    std::vector<Range> ranges;
    const auto add = [&](std::size_t begin, std::size_t size) {
        ranges.push_back({.begin = begin, .end = begin + size, .mask = false});
    };
    using Block = SettingsBlock;

    for (const auto& [begin, size] : std::to_array<std::pair<std::size_t, std::size_t>>({
             {offsetof(Block, unused_1), sizeof(Block::unused_1)},
             {offsetof(Block, unused_2), sizeof(Block::unused_2)},
             {offsetof(Block, unused_3), sizeof(Block::unused_3)},
             {offsetof(Block, unused_4), sizeof(Block::unused_4)},
             {offsetof(Block, unused_5), sizeof(Block::unused_5)},
             {offsetof(Block, unused_6), sizeof(Block::unused_6)},
             {offsetof(Block, unused_7), sizeof(Block::unused_7)},
             {offsetof(Block, unused_8), sizeof(Block::unused_8)},
             {offsetof(Block, unused_9), sizeof(Block::unused_9)},
             {offsetof(Block, unused_10), sizeof(Block::unused_10)},
             {offsetof(Block, unused_11), sizeof(Block::unused_11)},
             {offsetof(Block, unused_12), sizeof(Block::unused_12)},
             {offsetof(Block, unused_13), sizeof(Block::unused_13)},
             {offsetof(Block, unused_14), sizeof(Block::unused_14)},
             {offsetof(Block, unused_15), sizeof(Block::unused_15)},
             {offsetof(Block, unused_16), sizeof(Block::unused_16)},
             {offsetof(Block, unused_17), sizeof(Block::unused_17)},
             {offsetof(Block, unused_18), sizeof(Block::unused_18)},
             {offsetof(Block, unused_19), sizeof(Block::unused_19)},
         })) {
        add(begin, size);
    }

    for (std::size_t index = 0; index < std::tuple_size_v<decltype(Block::participants)>; ++index) {
        const std::size_t record = offsetof(Block, participants) + index * sizeof(Participant);
        add(record + offsetof(Participant, unused_1), sizeof(Participant::unused_1));
    }

    for (std::size_t index = 0; index < std::tuple_size_v<decltype(Block::roster)>; ++index) {
        const std::size_t record = offsetof(Block, roster) + index * sizeof(RosterRecord);
        add(record + offsetof(RosterRecord, unused_1), sizeof(RosterRecord::unused_1));
        add(record + offsetof(RosterRecord, unused_2), sizeof(RosterRecord::unused_2));
        add(record + offsetof(RosterRecord, unused_3), sizeof(RosterRecord::unused_3));

        for (std::size_t worm = 0; worm < std::tuple_size_v<decltype(RosterRecord::worms)>; ++worm) {
            const std::size_t at = record + offsetof(RosterRecord, worms) + worm * sizeof(RosterWorm);
            add(at + offsetof(RosterWorm, unused_1), sizeof(RosterWorm::unused_1));
            add(at + offsetof(RosterWorm, unused_2), sizeof(RosterWorm::unused_2));
            add(at + offsetof(RosterWorm, unused_3), sizeof(RosterWorm::unused_3));
        }
    }

    for (std::size_t index = 0; index < std::tuple_size_v<decltype(Block::alliances)>; ++index) {
        add(offsetof(Block, alliances) + index * sizeof(AllianceRow) + offsetof(AllianceRow, unused_1),
            sizeof(AllianceRow::unused_1));
    }

    return ranges;
}

}  // namespace

TEST_CASE("the table and the filler cover every byte of the block once", "[settings_field]") {
    // A field named in settings_block.hh but missing from the table leaves
    // its bytes uncovered.
    std::vector<int> covered(sizeof(SettingsBlock), 0);
    for (const std::vector<Range>& ranges : {element_ranges(), filler_ranges()}) {
        for (const Range& range : ranges) {
            for (std::size_t at = range.begin; at < range.end; ++at) {
                ++covered.at(at);
            }
        }
    }

    const auto wrong = std::ranges::find_if(covered, [](int times) { return times != 1; });
    CAPTURE(wrong - covered.begin());
    CHECK(wrong == covered.end());
}

TEST_CASE("the settings read only bytes the table names", "[settings_field]") {
    // Built field by field from the table, a block gives the settings the
    // whole pattern gives...
    const Settings whole = settings_in(pattern());
    CHECK(settings_in(pattern_where(true)) == whole);
    // ...and every other byte changes nothing.
    const Settings empty = settings_in(std::vector<std::uint8_t>(sizeof(SettingsBlock)));
    CHECK(settings_in(pattern_where(false)) == empty);
    CHECK_FALSE(whole == empty);
}

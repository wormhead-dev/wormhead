// SPDX-License-Identifier: GPL-3.0-or-later
// A game folder wh-match-setup's tests write for themselves, so the setup runs
// without the installed game (CI has none): a WA.exe holding made-up built-in
// schemes, and the archives a match reads, DATA\Gfx\Gfx.dir and Water.dir and
// a theme's Level.dir, built with wh-assets' test archives, in a temporary
// folder removed at the end.
#pragma once

#include <wh/assets/pictures/rgb.hh>
#include <wh/assets/sprites/sprite.hh>
#include <wh/filesystem/game_folder.hh>
#include <wh/match_setup/game_schemes.hh>

#include <support/archive_builder.hh>
#include <support/builtin_schemes_program.hh>
#include <support/bytes_builder.hh>
#include <support/level_archive_builder.hh>
#include <support/temp_folder.hh>

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <format>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace wh::match_setup::test {

using assets::test::ArchiveRecord;
using assets::test::Bytes;

// A picture of the primary archive: `width` x `height`, solid where `ink`
// says so, in one colour.
template <class Ink>
Bytes gfx_picture(std::uint16_t width, std::uint16_t height, Ink ink) {
    return assets::test::palette_picture(
        width, height, {assets::Rgb{.red = 200, .green = 100, .blue = 50}},
        [&](std::uint16_t x, std::uint16_t y) { return static_cast<std::uint8_t>(ink(x, y) ? 1 : 0); });
}

// The pictures the match reads from the primary archive: masks.img, the 32
// aim arrows, the stop sign and the girders at nine angles, each a small
// solid block of its own size.
inline std::vector<ArchiveRecord> gfx_records() {
    const auto solid = [](std::uint16_t, std::uint16_t) { return true; };
    std::vector<ArchiveRecord> records;
    records.push_back(
        {"masks.img", gfx_picture(96, 64, [](std::uint16_t x, std::uint16_t y) { return (x + y) % 3 != 0; })});

    for (std::size_t arrow = 0; arrow < 32; ++arrow) {
        records.push_back(
            {std::format("arrow{:02}.img", arrow), gfx_picture(static_cast<std::uint16_t>(8 + arrow % 4), 8, solid)});
    }

    records.push_back({"stopsign.img", gfx_picture(12, 12, solid)});

    for (std::size_t angle = 0; angle < 9; ++angle) {
        records.push_back(
            {std::format("grds{}.img", angle), gfx_picture(static_cast<std::uint16_t>(20 + angle), 6, solid)});
        records.push_back(
            {std::format("grdl{}.img", angle), gfx_picture(static_cast<std::uint16_t>(40 + angle), 6, solid)});
    }

    return records;
}

// A static sprite of one 1 x 1 frame at `rate`, looping, as the match
// registers it.
inline Bytes one_frame_sprite(std::uint32_t rate) {
    assets::test::BytesBuilder record;
    record.u32(assets::SPRITE_MAGIC).u32(0).u16(0x8008).u16(0);
    record.u32(rate).u16(std::to_underlying(assets::SpritePlayback::LOOP)).u16(1).u16(1).u16(1).align4();
    record.u32(0).s16(0).s16(0).s16(1).s16(1);
    record.zeros(4);
    record.patch_u32(4, static_cast<std::uint32_t>(record.size()));
    return record.take();
}

// The records without `name`.
inline std::vector<ArchiveRecord> without_record(std::vector<ArchiveRecord> records, std::string_view name) {
    return assets::test::without(std::move(records), std::string(name));
}

// The records with `name` spoilt: its first byte is no longer the magic.
inline std::vector<ArchiveRecord> spoilt_record(std::vector<ArchiveRecord> records, std::string_view name) {
    return assets::test::spoilt(std::move(records), std::string(name));
}

// An archive whose record `name` claims to run past the end of the file.
inline Bytes archive_with_record_outside(const std::vector<ArchiveRecord>& records, std::string_view name) {
    Bytes bytes = assets::test::archive_bytes(records);
    const auto table = static_cast<std::size_t>(bytes[8]) | static_cast<std::size_t>(bytes[9]) << 8 |
                       static_cast<std::size_t>(bytes[10]) << 16 | static_cast<std::size_t>(bytes[11]) << 24;
    const auto found =
        std::search(bytes.begin() + static_cast<std::ptrdiff_t>(table), bytes.end(), name.begin(), name.end());
    if (found != bytes.end()) {
        std::fill(found - 4, found, std::uint8_t{0x7F});
    }

    return bytes;
}

class SyntheticGame {
public:
    // A game folder holding a WA.exe with the made-up built-in schemes.
    SyntheticGame() { write(GAME_PROGRAM_FILE, assets::test::builtin_schemes_program()); }

    // `bytes` at `relative` through GameFolder::write, which takes the name
    // of an entry already there in any case, as a Windows folder does
    // ("DATA" and "Data" are one folder), so GameFolder::find, which takes
    // the first entry of the name, sees every file.
    void write(std::string_view relative, const Bytes& bytes) const { REQUIRE(folder().write(relative, bytes)); }

    void archive(std::string_view relative, const std::vector<ArchiveRecord>& records) const {
        write(relative, assets::test::archive_bytes(records));
    }

    // The primary Gfx archive, the water archive (empty: its table's
    // sprites are left out) and `level` at `level_path`.
    void install(const std::vector<ArchiveRecord>& gfx, std::string_view level_path,
                 const std::vector<ArchiveRecord>& level) const {
        archive("DATA\\Gfx\\Gfx.dir", gfx);
        archive("DATA\\Gfx\\Water.dir", {});
        archive(level_path, level);
    }

    [[nodiscard]] filesystem::GameFolder folder() const { return filesystem::GameFolder(temp_.root()); }

private:
    wh::testing::TempFolder temp_{"wh-match-setup-tests"};
};

}  // namespace wh::match_setup::test

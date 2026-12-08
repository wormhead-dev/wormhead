// SPDX-License-Identifier: GPL-3.0-or-later
// wh::assets::sprite_table: the tables' shape and known entries,
// the fallback lookup, the bungee frame limit and a sprite's frame limit, and
// the file each of wh::ids's sprite names loads.
#include <wh/assets/sprites/sprite_table.hh>
#include <wh/ids/sprite_ids.hh>

#include <support/bytes_builder.hh>

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstdint>
#include <set>
#include <span>
#include <string>
#include <utility>
#include <vector>

using wh::assets::DirArchive;
using wh::assets::FrameRounding;
using wh::assets::SpriteTableEntry;
using wh::assets::test::Bytes;
using wh::assets::test::BytesBuilder;

namespace {

const SpriteTableEntry& entry_with_id(std::span<const SpriteTableEntry> table, std::uint16_t id) {
    const auto found = std::ranges::find(table, id, &SpriteTableEntry::id);
    REQUIRE(found != table.end());
    return *found;
}

// A one-bucket-per-name archive holding empty records with these names.
DirArchive archive_of(const std::vector<std::string>& names) {
    BytesBuilder file;
    file.u32(wh::assets::DIR_MAGIC).u32(0).u32(12).u32(0);
    std::vector<std::uint32_t> heads(1024, 0);
    std::uint32_t link = 4 + 1024 * 4;
    std::vector<std::uint32_t> links;

    for (const std::string& name : names) {
        links.push_back(link);
        link += static_cast<std::uint32_t>(12 + name.size() + 1);
    }

    for (std::size_t index = 0; index < names.size(); ++index) {
        heads[wh::assets::dir_name_hash(names[index])] = links[index];
    }

    for (const std::uint32_t head : heads) {
        file.u32(head);
    }

    for (const std::string& name : names) {
        file.u32(0).u32(0).u32(0).text(name).u8(0);
    }

    file.patch_u32(4, static_cast<std::uint32_t>(file.size()));
    auto archive = DirArchive::open(file.take());
    REQUIRE(archive.has_value());
    return std::move(*archive);
}

void check_table(std::span<const SpriteTableEntry> table) {
    std::set<std::uint16_t> ids;

    for (const SpriteTableEntry& entry : table) {
        CHECK(entry.id >= 1);
        CHECK(entry.id <= 0x3FF);
        CHECK(ids.insert(entry.id).second);
        CHECK(entry.file.ends_with(".spr"));
        CHECK((entry.fallback.empty() || entry.fallback.ends_with(".spr")));
        CHECK(entry.frame_limit == 0);
    }
}

}  // namespace

TEST_CASE("the three tables hold WA.exe's sprites with unique ids", "[sprite_table]") {
    CHECK(wh::assets::gfx_sprites().size() == 629);
    CHECK(wh::assets::bungee_sprites().size() == 1);
    CHECK(wh::assets::water_sprites().size() == 62);
    check_table(wh::assets::gfx_sprites());
    check_table(wh::assets::bungee_sprites());
    check_table(wh::assets::water_sprites());
}

TEST_CASE("known entries carry their files, fallbacks and flags", "[sprite_table]") {
    const auto gfx = wh::assets::gfx_sprites();
    CHECK(gfx[0].id == 0x06A);
    CHECK(gfx[0].file == "fallout.spr");
    CHECK(entry_with_id(gfx, 0x030).file == "missile.spr");
    const SpriteTableEntry& bazooka4 = entry_with_id(gfx, 0x2AD);
    CHECK(bazooka4.file == "wbaz4.spr");
    CHECK(bazooka4.fallback == "wbaz.spr");
    const SpriteTableEntry& super_sheep = entry_with_id(gfx, 0x09A);
    CHECK(super_sheep.file == "spsheep1.spr");
    CHECK(super_sheep.registration_flags == 1);
    CHECK(wh::assets::rounding_of(super_sheep) == FrameRounding::ROUND);
    CHECK(wh::assets::rounding_of(bazooka4) == FrameRounding::TRUNCATE);
    CHECK(wh::assets::bungee_sprites()[0].file == "wbungee.spr");
    CHECK(wh::assets::bungee_sprites()[0].id == 0x092);
    CHECK(wh::assets::water_sprites()[0].file == "bubble1.spr");
    CHECK(std::ranges::count_if(gfx, [](const SpriteTableEntry& entry) { return !entry.fallback.empty(); }) == 12);
}

TEST_CASE("a sprite id's name is the file its table entry loads", "[sprite_table]") {
    using wh::ids::Sprite;
    const auto gfx = wh::assets::gfx_sprites();
    CHECK(entry_with_id(gfx, std::to_underlying(Sprite::WROLL)).file == "wroll.spr");
    CHECK(entry_with_id(gfx, std::to_underlying(Sprite::SHEEPLAU)).file == "sheeplau.spr");
    CHECK(entry_with_id(gfx, std::to_underlying(Sprite::GRENADE)).file == "grenade.spr");
    CHECK(entry_with_id(gfx, std::to_underlying(Sprite::CMARKER)).file == "cmarker.spr");
    CHECK(entry_with_id(gfx, std::to_underlying(Sprite::WBRTH1)).file == "wbrth1.spr");
    // A dash in the file's name is an underscore in the sprite's.
    CHECK(entry_with_id(gfx, std::to_underlying(Sprite::PETROL_1)).file == "petrol-1.spr");
    CHECK(entry_with_id(gfx, std::to_underlying(Sprite::PETROL1)).file == "petrol1.spr");

    const auto water = wh::assets::water_sprites();
    CHECK(entry_with_id(water, std::to_underlying(Sprite::BUBBLE1)).file == "bubble1.spr");
    CHECK(entry_with_id(water, std::to_underlying(Sprite::WDROWN)).file == "wdrown.spr");
    // A file registered again under a later id: its name carries the id.
    CHECK(entry_with_id(water, std::to_underlying(Sprite::GRAVE1_628)).file == "grave1.spr");
    CHECK(entry_with_id(water, std::to_underlying(Sprite::MINEON_643)).file == "mineon.spr");

    CHECK(entry_with_id(wh::assets::bungee_sprites(), std::to_underlying(Sprite::WBUNGEE)).file == "wbungee.spr");
}

TEST_CASE("the sprites registered one by one are in none of the tables", "[sprite_table]") {
    using wh::ids::Sprite;
    for (const Sprite single : {Sprite::CDROM, Sprite::LAYER, Sprite::BACK, Sprite::DEBRIS}) {
        const std::uint16_t id = std::to_underlying(single);
        INFO("sprite " << id);
        for (const auto table :
             {wh::assets::gfx_sprites(), wh::assets::bungee_sprites(), wh::assets::water_sprites()}) {
            CHECK(std::ranges::find(table, id, &SpriteTableEntry::id) == table.end());
        }
    }
}

TEST_CASE("the bungee worm keeps 16 frames from settings version 8", "[sprite_table]") {
    CHECK(wh::assets::bungee_frame_limit(-1) == 0);
    CHECK(wh::assets::bungee_frame_limit(7) == 0);
    CHECK(wh::assets::bungee_frame_limit(8) == 16);
    CHECK(wh::assets::bungee_frame_limit(500) == 16);
}

TEST_CASE("a missing file falls back to its fallback, when it has one", "[sprite_table]") {
    const DirArchive old_gfx = archive_of({"wbaz.spr", "missile.spr"});
    const DirArchive new_gfx = archive_of({"wbaz4.spr", "wbaz.spr"});
    const DirArchive neither = archive_of({"other.spr"});
    const SpriteTableEntry& bazooka4 = entry_with_id(wh::assets::gfx_sprites(), 0x2AD);
    const SpriteTableEntry& missile = entry_with_id(wh::assets::gfx_sprites(), 0x030);
    CHECK(wh::assets::find_sprite(old_gfx, bazooka4).value().name == "wbaz.spr");
    CHECK(wh::assets::find_sprite(new_gfx, bazooka4).value().name == "wbaz4.spr");
    CHECK(wh::assets::find_sprite(old_gfx, missile).value().name == "missile.spr");
    CHECK_FALSE(wh::assets::find_sprite(neither, missile).has_value());
    CHECK_FALSE(wh::assets::find_sprite(neither, bazooka4).has_value());
}

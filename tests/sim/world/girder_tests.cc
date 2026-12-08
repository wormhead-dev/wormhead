// SPDX-License-Identifier: GPL-3.0-or-later
// Girders (world/girder.cc): where one fits and landing one, and the
// Girder's launch.
#include <weapons/launch.hh>
#include <world/girder.hh>
#include <worms/worm.hh>

#include <support/match_checks.hh>
#include <support/test_world.hh>

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <string_view>
#include <utility>

using namespace wh::sim;
using testing::TestWorld;
using wh::sim::testing::solid_at;

namespace {

// A girder picture `width` by `height`, solid but for its top-left pixel.
CollisionMask girder_picture(std::int32_t width, std::int32_t height) {
    CollisionMask mask = testing::empty_mask(width, height);
    testing::fill(mask, 0, 0, width, height);
    mask.rows[0] = static_cast<std::uint8_t>(mask.rows[0] & ~1u);
    return mask;
}

// A map 64 x 64 with the water at 60; worm 1 of team 1 stands at (10, 10);
// handle 1 is a girder 10 x 4.
class Site : public TestWorld {
public:
    Site() : TestWorld({1}) {
        state.setup.map_width = 64;
        state.setup.map_height = 64;
        state.data.frame.water_level = 60;
        state.setup.target_images[1] = girder_picture(10, 4);
        place_worm(1, 1, 10, 10);
    }

    bool fits(std::int32_t x, std::int32_t y, std::int32_t handle = 1) {
        return girder_fits(state, worm_id(1, 1), handle, x, y);
    }

    [[nodiscard]] bool noted(std::string_view part) const {
        return std::ranges::find(state.unported.parts, part) != state.unported.parts.end();
    }
};

}  // namespace

TEST_CASE("a girder fits inside the map, clear of the landscape", "[girder]") {
    Site site;
    CHECK(site.fits(30, 30));
    // Its corner is (x - 5, y - 2): it must stay inside the map.
    CHECK(site.fits(5, 2));
    CHECK_FALSE(site.fits(4, 2));
    CHECK_FALSE(site.fits(5, 1));
    CHECK(site.fits(59, 30));
    CHECK_FALSE(site.fits(60, 30));
    site.state.data.frame.water_level = 900;
    CHECK(site.fits(30, 62));
    CHECK_FALSE(site.fits(30, 63));
}

TEST_CASE("from logic version 252 a girder must end above the water", "[girder]") {
    for (const std::int32_t version : {252, 251}) {
        CAPTURE(version);
        Site site;
        site.state.settings.logic_version = version;
        CHECK(site.fits(30, 58));
        CHECK(site.fits(30, 59) == (version < 252));
    }
}

TEST_CASE("a girder must lie within the scheme's reach of the worm", "[girder]") {
    for (const std::int32_t version : {31, 30}) {
        CAPTURE(version);
        Site site;
        site.state.settings.logic_version = version;
        site.state.settings.girder_reach = 30;
        // From logic version 31 the reach is measured from the girder's
        // middle, before it from its corner (5, 2 nearer the worm).
        CHECK(site.fits(30, 20));
        CHECK(site.fits(36, 20) == (version < 31));
        CHECK_FALSE(site.fits(45, 20));
    }
}

TEST_CASE("a girder does not fit over the landscape or a targetable entity", "[girder]") {
    Site landscape;
    landscape.entity(landscape.landscape).targetable = 1;
    landscape.solid(34, 31, 35, 32);
    CHECK_FALSE(landscape.fits(30, 30));
    // The picture's empty corner may lie over it.
    CHECK(landscape.fits(39, 33));
    landscape.state.settings.girders_overlap = true;
    CHECK(landscape.fits(30, 30));

    Site stone;
    const ObjectId id = stone.add_stone(33, 31);
    CHECK_FALSE(stone.fits(30, 30));
    stone.entity(id).targetable = 0;
    CHECK(stone.fits(30, 30));
    // An entity of a shape the game data did not give blocks nothing.
    stone.entity(id).targetable = 1;
    stone.entity(id).shape = 40;
    CHECK(stone.fits(30, 30));
    stone.entity(id).shape = 99;
    CHECK(stone.fits(30, 30));
}

TEST_CASE("an entity beside a girder, or one gone from its list, does not block it", "[girder]") {
    // Above the girder, across its columns.
    Site above;
    above.add_stone(33, 27);
    CHECK(above.fits(30, 30));
    // Its slot in the list emptied.
    Site emptied;
    const ObjectId stone = emptied.add_stone(33, 31);
    destroy_entity(emptied.state, stone);
    CHECK(emptied.fits(30, 30));
}

TEST_CASE("from logic version 484 the entities of world list 13 do not block a girder", "[girder]") {
    for (const std::int32_t version : {484, 483}) {
        CAPTURE(version);
        Site site;
        site.state.settings.logic_version = version;
        site.add_stone(33, 31, layer_bit(Layer::LANDSCAPE), static_cast<Layer>(13));
        CHECK(site.fits(30, 30) == (version >= 484));
    }
}

TEST_CASE("a girder whose picture the game data did not give does not fit, and lands nothing", "[girder]") {
    for (const std::int32_t handle : {2, -1, 19}) {
        CAPTURE(handle);
        Site site;
        CHECK_FALSE(site.fits(30, 30, handle));
        CHECK(site.noted("a target image the game data did not give"));
        const CollisionMask before = site.state.landscape.mask;
        land_girder(site.state, handle, 30, 30);
        CHECK(site.state.landscape.mask == before);
    }
}

TEST_CASE("a girder lands as landscape where its picture is solid, inside the mask", "[girder]") {
    Site site;
    land_girder(site.state, 1, 30, 30);
    CHECK_FALSE(solid_at(site.state, 25, 28));  // the picture's empty corner
    CHECK(solid_at(site.state, 26, 28));
    CHECK(solid_at(site.state, 34, 31));
    CHECK_FALSE(solid_at(site.state, 35, 31));
    CHECK_FALSE(solid_at(site.state, 30, 32));
    // At the mask's edges the rest is cut off.
    land_girder(site.state, 1, 2, 1);
    CHECK(solid_at(site.state, 0, 0));
    land_girder(site.state, 1, 62, 63);
    CHECK(solid_at(site.state, 63, 63));
}

TEST_CASE("the Girder's shot lands the girder on the worm's target and counts it", "[girder]") {
    for (const std::int32_t handle : {1, 0, 2}) {
        CAPTURE(handle);
        Site site;
        WeaponDef weapon{};
        weapon.aim_style = AimStyle::IN_PLACE;
        weapon.type = std::to_underlying(InPlaceType::GIRDER);
        WormBlock& block = site.worm(1, 1).block;
        block.target_handle = handle;
        block.target_x = 30 << 16;
        block.target_y = 30 << 16;
        site.record(1, 1).turn_seconds = 1;
        site.record(1, 1).teleports = 2;
        site.call(site.worm_id(1, 1),
                  [&](auto&, MatchDelivery& delivery) { launch_shot(delivery, weapon, LaunchParams{}); });
        // The test's game data gives handle 1's picture only.
        CHECK(solid_at(site.state, 30, 30) == (handle == 1));
        CHECK(site.record(1, 1).turn_seconds == (handle != 0 ? 4 : 1));
        CHECK(site.record(1, 1).teleports == (handle != 0 ? 12 : 2));
        // A frontend hears the girder landed.
        CHECK(site.events.told<LandImaged>().size() == (handle == 1 ? 1U : 0U));

        if (handle == 1) {
            CHECK(site.events.told<LandImaged>()[0] ==
                  LandImaged{.kind = LandImageKind::GIRDER, .index = 1, .x = 30, .y = 30});
        }
    }
}

TEST_CASE("a girder's landing is heard at the target: a girder, or nothing but a pop", "[girder]") {
    struct Case {
        std::int32_t handle;
        std::int32_t version;
        wh::ids::EffectSample sound;
    };

    for (const Case& test :
         {Case{1, 400, wh::ids::EffectSample::GIRDER_IMPACT}, Case{0, 33, wh::ids::EffectSample::CRATE_POP},
          Case{0, 32, wh::ids::EffectSample::GIRDER_IMPACT}}) {
        CAPTURE(test.handle, test.version);
        Site site;
        site.state.settings.logic_version = test.version;
        WeaponDef weapon{};
        weapon.aim_style = AimStyle::IN_PLACE;
        weapon.type = std::to_underlying(InPlaceType::GIRDER);
        WormBlock& block = site.worm(1, 1).block;
        block.target_handle = test.handle;
        block.target_x = 30 << 16;
        block.target_y = 31 << 16;
        site.call(site.worm_id(1, 1),
                  [&](auto&, MatchDelivery& delivery) { launch_shot(delivery, weapon, LaunchParams{}); });
        const auto queued = site.events.told<SoundQueued>();
        REQUIRE(queued.size() == 1);
        CHECK(queued[0].sound == wh::ids::Sound{test.sound});
        CHECK(queued[0].priority == 3);
        CHECK(queued[0].source == SoundSource{.from = Heard::POINT,
                                              .x = wh::math::Fixed::from_int(30),
                                              .y = wh::math::Fixed::from_int(31),
                                              .object = NO_OBJECT});
    }
}

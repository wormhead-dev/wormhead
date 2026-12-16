// SPDX-License-Identifier: GPL-3.0-or-later
// wh::renderer::match_view's oil drums, gravestones, mines, crates, crate
// pointers and fires.
#include <wh/renderer/match_view/objects/objects.hh>

#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <limits>
#include <optional>
#include <string>
#include <variant>
#include <vector>

using wh::math::Fixed;
using wh::renderer::ImageId;
using wh::renderer::SortKey;
using wh::renderer::WorldImage;
using wh::renderer::WorldSprite;
using wh::renderer::match_view::CrateScene;
using wh::renderer::match_view::CrateTarget;
using wh::renderer::match_view::ObjectDrawError;
using wh::renderer::match_view::ObjectText;
using wh::renderer::match_view::TextImageError;
using wh::renderer::match_view::TextRequest;
using wh::renderer::match_view::TextResult;

namespace {

namespace sim = wh::sim;

constexpr Fixed px(std::int32_t value) { return Fixed::from_int(value); }

// Texts are 4 pixels a character by 10; each text object its own image.
class FakePictures final : public wh::renderer::match_view::ObjectPictures {
public:
    std::expected<TextResult, TextImageError> render(ObjectText text, const TextRequest& request) override {
        drawn.push_back({text, std::string(request.text), request.slot, request.background, request.border});

        if (fail) {
            return std::unexpected(*fail);
        }

        return TextResult{.image = ImageId{static_cast<std::uint32_t>(text) + 1},
                          .width = static_cast<std::int32_t>(request.text.size()) * 4,
                          .height = 10};
    }

    struct Drawn {
        ObjectText text;
        std::string string;
        std::int32_t slot;
        std::int32_t background;
        std::int32_t border;
    };

    std::vector<Drawn> drawn;
    std::optional<TextImageError> fail;
};

wh::renderer::match_view::ObjectLabels labelled() {
    return {.precise = true, .background = 5, .border = 6, .highlight = 8};
}

const WorldSprite& sprite_at(const wh::renderer::DrawList& list, std::size_t index) {
    return std::get<WorldSprite>(list.records()[index]);
}

const WorldImage& image_at(const wh::renderer::DrawList& list, std::size_t index) {
    return std::get<WorldImage>(list.records()[index]);
}

}  // namespace

TEST_CASE("objects under water show their underwater pictures", "[objects]") {
    CHECK(wh::renderer::match_view::underwater_sprite(0x40000 | 47) == (0x40000 | 0x284));
    CHECK(wh::renderer::match_view::underwater_sprite(113) == 0x281);
    CHECK(wh::renderer::match_view::underwater_sprite(175) == 665);
    CHECK(wh::renderer::match_view::underwater_sprite(178) == 668);
    CHECK(wh::renderer::match_view::underwater_sprite(0x20000 | 44) == (0x20000 | 44));
    CHECK(wh::renderer::match_view::underwater_sprite(179) == 179);
}

TEST_CASE("objects are labelled while few of the worms' tags are left off", "[objects]") {
    CHECK(wh::renderer::match_view::labels_shown({.tags_left_off = 2}));
    CHECK_FALSE(wh::renderer::match_view::labels_shown({.tags_left_off = 3}));
    CHECK_FALSE(wh::renderer::match_view::labels_shown({.tags_left_off = 2, .compact_tags = true}));
    CHECK(wh::renderer::match_view::object_error(TextImageError::NO_FONT) == ObjectDrawError::TEXT_NO_FONT);
    CHECK(wh::renderer::match_view::object_error(TextImageError::FONT_SLOT_OUT_OF_TABLE) ==
          ObjectDrawError::TEXT_FONT_OUT_OF_TABLE);
}

TEST_CASE("an oil drum dents by its push damage and turns with the frames", "[objects][drum]") {
    wh::renderer::match_view::OilDrumScene drum{
        .x = px(10), .y = px(20), .handle = 3, .push_damage = 30, .push_damage_limit = 50, .frame_count = 75};
    wh::renderer::DrawList list;
    REQUIRE(wh::renderer::match_view::draw_oil_drum(drum, list).has_value());
    CHECK(sprite_at(list, 0) ==
          WorldSprite{.key = SortKey{0x100004}, .x = px(10), .y = px(20), .sprite = 112, .phase = 0x18000});
    drum.push_damage = 500;
    drum.drowned = true;
    REQUIRE(wh::renderer::match_view::draw_oil_drum(drum, list).has_value());
    CHECK(sprite_at(list, 1).sprite == 0x281);
    drum.push_damage_limit = 0;
    CHECK(wh::renderer::match_view::draw_oil_drum(drum, list) == std::unexpected(ObjectDrawError::DENT_DIVIDE_FAULT));
    CHECK(list.records().size() == 2);
}

TEST_CASE("a gravestone shows its team's sprite or the team's own picture", "[objects][grave]") {
    wh::renderer::match_view::GravestoneScene grave{.x = px(10),
                                                    .y = px(40),
                                                    .handle = 2,
                                                    .team_sprite = 5,
                                                    .spin = 1,
                                                    .sprite_spin = 77,
                                                    .pictures = {{{ImageId{1}, 12, 16}, {ImageId{2}, 13, 17}}}};
    wh::renderer::DrawList list;
    wh::renderer::match_view::draw_gravestone(grave, list);
    CHECK(sprite_at(list, 0) ==
          WorldSprite{.key = SortKey{0x140002}, .x = px(10), .y = px(40), .sprite = 0x40000 | 18, .phase = 77});
    grave.spin = 0;
    grave.has_drowned = true;
    grave.team_sprite = 1;  // 14 under water
    wh::renderer::match_view::draw_gravestone(grave, list);
    CHECK(sprite_at(list, 1).sprite == 0x274);
    grave.team_sprite = 0;
    wh::renderer::match_view::draw_gravestone(grave, list);
    CHECK(image_at(list, 2) == WorldImage{.key = SortKey{0x140002},
                                          .x = px(10),
                                          .y = px(28),
                                          .image = ImageId{2},
                                          .source_right = 13,
                                          .source_bottom = 17,
                                          .blit_flags = 1});
    grave.has_drowned = false;
    wh::renderer::match_view::draw_gravestone(grave, list);
    CHECK(image_at(list, 3).image == ImageId{1});
}

TEST_CASE("a mine blinks while its fuse runs and is labelled with it", "[objects][mine]") {
    wh::renderer::match_view::MineScene mine{.x = px(10),
                                             .y = px(40),
                                             .angle = 0x1000,
                                             .spin = 0x200,
                                             .handle = 3,
                                             .set_off = true,
                                             .fuse_ms = 250,
                                             .between_frames = 0x8000,
                                             .labels = labelled()};
    FakePictures pictures;
    wh::renderer::DrawList list;
    REQUIRE(wh::renderer::match_view::draw_mine(mine, pictures, list).has_value());
    CHECK(list.readable()[0] == 0);
    CHECK(list.readable()[1] == 1);
    CHECK(sprite_at(list, 0) ==
          WorldSprite{.key = SortKey{0xA0007}, .x = px(10), .y = px(40), .sprite = 45, .phase = 0x1100});
    CHECK(image_at(list, 1) == WorldImage{.key = SortKey{0xD0206},
                                          .x = px(10),
                                          .y = px(22),
                                          .image = ImageId{1},
                                          .source_right = 16,
                                          .source_bottom = 10,
                                          .blit_flags = 0});
    CHECK(pictures.drawn[0].string == "0.26");
    CHECK(pictures.drawn[0].slot == 7);

    mine.fuse_ms = 500;  // its second quarter: off
    mine.labels.precise = false;
    REQUIRE(wh::renderer::match_view::draw_mine(mine, pictures, list).has_value());
    CHECK(sprite_at(list, 2).sprite == 47);
    CHECK(list.records().size() == 3);

    mine.set_off = false;
    mine.drowned = true;
    mine.labels = labelled();
    mine.labels.tags_left_off = 3;
    REQUIRE(wh::renderer::match_view::draw_mine(mine, pictures, list).has_value());
    CHECK(sprite_at(list, 3) ==
          WorldSprite{.key = SortKey{0x120007}, .x = px(10), .y = px(40), .sprite = 0x284, .phase = 0});
    CHECK(list.records().size() == 4);

    mine.drowned = false;
    mine.halve_impulse = true;
    mine.labels = labelled();
    pictures.fail = TextImageError::NO_FONT;
    CHECK(wh::renderer::match_view::draw_mine(mine, pictures, list) == std::unexpected(ObjectDrawError::TEXT_NO_FONT));
    CHECK(sprite_at(list, 4).sprite == 0x284);
    CHECK(sprite_at(list, 4).phase == 0x1100);
}

TEST_CASE("a mine's fuse reads as a dud, unknown, whole or exact seconds", "[objects][mine]") {
    wh::renderer::match_view::MineScene mine{.fuse_ms = 3000};
    CHECK(wh::renderer::match_view::mine_fuse_text(mine) == "3");
    mine.launch_last = -1;
    CHECK(wh::renderer::match_view::mine_fuse_text(mine) == "3.00");
    mine.launch_last = 0;
    mine.placed_mine_fuse = -1;
    CHECK(wh::renderer::match_view::mine_fuse_text(mine) == "3.00");
    mine.placed_mine_fuse = 0;
    mine.set_off = true;
    CHECK(wh::renderer::match_view::mine_fuse_text(mine) == "3.00");
    mine.fuse_ms = -1;
    CHECK(wh::renderer::match_view::mine_fuse_text(mine) == "?");
    mine.registry_fuse = -5;
    CHECK(wh::renderer::match_view::mine_fuse_text(mine) == "?");
    mine.registry_fuse = 1021;  // whole frames rounded up: 1.04
    mine.set_off = false;
    CHECK(wh::renderer::match_view::mine_fuse_text(mine) == "1.04");
    mine.fuse_ms = std::numeric_limits<std::int32_t>::max();
    CHECK(wh::renderer::match_view::mine_fuse_text(mine) == "2147483");
    mine.set_off = true;  // rounded up, it wraps negative as WA.exe's does
    CHECK(wh::renderer::match_view::mine_fuse_text(mine) == "-2147483.-62");
    mine.dud = true;
    CHECK(wh::renderer::match_view::mine_fuse_text(mine) == "Dud");
}

TEST_CASE("a crate's sprite follows its look and state", "[objects][crate]") {
    CrateScene crate{.look = sim::CrateKind::WEAPON, .sway = 0x12345};
    CHECK(wh::renderer::match_view::crate_sprite(crate) ==
          wh::renderer::match_view::CrateSprite{.sprite = 96, .phase = 0x2345});
    crate.ends_match = true;
    CHECK(wh::renderer::match_view::crate_sprite(crate).sprite == 103);
    crate.look = sim::CrateKind::HEALTH;
    CHECK(wh::renderer::match_view::crate_sprite(crate).sprite == 104);
    crate.look = sim::CrateKind::UTILITY;
    CHECK(wh::renderer::match_view::crate_sprite(crate).sprite == 105);
    crate.ends_match = false;
    CHECK(wh::renderer::match_view::crate_sprite(crate).sprite == 98);
    crate.look = sim::CrateKind::HEALTH;
    CHECK(wh::renderer::match_view::crate_sprite(crate).sprite == 97);
    crate.look = sim::CrateKind::WEAPONS;
    CHECK(wh::renderer::match_view::crate_sprite(crate).sprite == 102);
    crate.look = sim::CrateKind::TIMED;
    CHECK(wh::renderer::match_view::crate_sprite(crate).sprite == 92);
    crate.ends_match = true;
    CHECK(wh::renderer::match_view::crate_sprite(crate).sprite == 93);
    crate.target = CrateTarget::WORM;
    CHECK(wh::renderer::match_view::crate_sprite(crate).sprite == 95);
    crate.ends_match = false;
    CHECK(wh::renderer::match_view::crate_sprite(crate).sprite == 94);
    crate.target = static_cast<CrateTarget>(2);
    CHECK(wh::renderer::match_view::crate_sprite(crate).sprite == 0);
    crate.look = static_cast<sim::CrateKind>(9);
    CHECK(wh::renderer::match_view::crate_sprite(crate).sprite == 0);

    crate.state = sim::CrateState::DROPPING;
    crate.parachute_wait = 0x3000;
    crate.look = sim::CrateKind::WEAPON;
    CHECK(wh::renderer::match_view::crate_sprite(crate) ==
          wh::renderer::match_view::CrateSprite{.sprite = 107, .phase = 0xD000});
    crate.look = sim::CrateKind::HEALTH;
    CHECK(wh::renderer::match_view::crate_sprite(crate).sprite == 108);
    crate.look = sim::CrateKind::UTILITY;
    CHECK(wh::renderer::match_view::crate_sprite(crate).sprite == 109);
    crate.look = sim::CrateKind::WEAPONS;
    CHECK(wh::renderer::match_view::crate_sprite(crate).sprite == 102);
    crate.state = sim::CrateState::PARACHUTE;
    CHECK(wh::renderer::match_view::crate_sprite(crate).sprite == 102);
    crate.look = sim::CrateKind::WEAPON;
    CHECK(wh::renderer::match_view::crate_sprite(crate) ==
          wh::renderer::match_view::CrateSprite{.sprite = 99, .phase = 0x2345});
    crate.look = sim::CrateKind::HEALTH;
    CHECK(wh::renderer::match_view::crate_sprite(crate).sprite == 100);
    crate.look = sim::CrateKind::UTILITY;
    CHECK(wh::renderer::match_view::crate_sprite(crate).sprite == 101);
    crate.state = sim::CrateState::SINKING;
    CHECK(wh::renderer::match_view::crate_sprite(crate).sprite == 0x27E);
}

TEST_CASE("the super weapons' names blink over crates", "[objects][crate]") {
    using enum wh::ids::Weapon;

    for (const wh::ids::Weapon weapon : {EARTH_QUAKE, SUICIDE_BOMBER, POSTAL_STRIKE, MINE_STRIKE, MOLE_SQUADRON,
                                         BRIDGEKIT, SCALES, SUPER_BANANA, SALLY_ARMY, MB_BOMB, MING_VASE, SHEEP_STRIKE,
                                         CARPET_BOMB, DONKEY, NUCLEAR_BOMB, ARMAGEDDON, FREEZE, MAGIC_BULLET}) {
        CHECK(wh::renderer::match_view::weapon_name_blinks(weapon, false));
    }

    for (const wh::ids::Weapon weapon : {BAZOOKA, AXE, SHOTGUN, SELECT_WORM, JET_PACK}) {
        CHECK_FALSE(wh::renderer::match_view::weapon_name_blinks(weapon, false));
    }

    CHECK(wh::renderer::match_view::weapon_name_blinks(SELECT_WORM, true));
    CHECK_FALSE(wh::renderer::match_view::weapon_name_blinks(SURRENDER, true));
}

TEST_CASE("a weapon crate is labelled with its weapon, a timed one with its fuse", "[objects][crate]") {
    CrateScene crate{.x = px(100),
                     .y = px(50),
                     .handle = 4,
                     .look = sim::CrateKind::WEAPON,
                     .weapon = wh::ids::Weapon::NUCLEAR_BOMB,
                     .weapon_name = "Nuke",
                     .labels = labelled()};
    crate.labels.frame_count = 25;
    crate.labels.tags_see_through = true;
    FakePictures pictures;
    wh::renderer::DrawList list;
    REQUIRE(wh::renderer::match_view::draw_crate(crate, pictures, list).has_value());
    REQUIRE(list.records().size() == 2);
    CHECK(list.readable()[0] == 1);
    CHECK(list.readable()[1] == 0);
    CHECK(image_at(list, 0) == WorldImage{.key = SortKey{0xD0208},
                                          .x = px(100),
                                          .y = px(18),
                                          .image = ImageId{2},
                                          .source_right = 16,
                                          .source_bottom = 10,
                                          .blit_flags = 0x4000000});
    CHECK(pictures.drawn[0].slot == 6);
    CHECK(sprite_at(list, 1) ==
          WorldSprite{.key = SortKey{0xB0008}, .x = px(100), .y = px(50), .sprite = 96, .phase = 0});

    crate.labels.frame_count = 0;  // not blinking now
    crate.labels.tags_see_through = false;
    REQUIRE(wh::renderer::match_view::draw_crate(crate, pictures, list).has_value());
    CHECK(pictures.drawn[1].slot == 7);
    list.clear();
    crate.weapon = wh::ids::Weapon::NONE;
    REQUIRE(wh::renderer::match_view::draw_crate(crate, pictures, list).has_value());
    CHECK(pictures.drawn[2].string == "???");
    CHECK(pictures.drawn[2].slot == 7);
    CHECK(image_at(list, 0).blit_flags == 0);
    list.clear();

    crate.weapon = wh::ids::Weapon::BAZOOKA;
    crate.labels.precise = false;
    REQUIRE(wh::renderer::match_view::draw_crate(crate, pictures, list).has_value());
    CHECK(list.records().size() == 1);  // no label
    crate.labels.contents_shown = true;
    REQUIRE(wh::renderer::match_view::draw_crate(crate, pictures, list).has_value());
    CHECK(pictures.drawn[3].slot == 7);
    crate.labels.tags_left_off = 3;
    REQUIRE(wh::renderer::match_view::draw_crate(crate, pictures, list).has_value());
    CHECK(list.records().size() == 4);

    crate.look = sim::CrateKind::WEAPONS;
    crate.labels.tags_left_off = 0;
    REQUIRE(wh::renderer::match_view::draw_crate(crate, pictures, list).has_value());
    CHECK(sprite_at(list, 4) ==
          WorldSprite{.key = SortKey{0xF0008}, .x = px(100), .y = px(46), .sprite = 102, .phase = 0});

    crate.look = sim::CrateKind::UTILITY;
    pictures.fail = TextImageError::FONT_SLOT_OUT_OF_TABLE;
    CHECK(wh::renderer::match_view::draw_crate(crate, pictures, list) ==
          std::unexpected(ObjectDrawError::TEXT_FONT_OUT_OF_TABLE));
}

TEST_CASE("a timed crate's fuse turns red in its last three seconds", "[objects][crate]") {
    CrateScene crate{
        .x = px(100), .y = px(50), .handle = 1, .look = sim::CrateKind::TIMED, .fuse_ms = 4001, .labels = labelled()};
    FakePictures pictures;
    wh::renderer::DrawList list;
    REQUIRE(wh::renderer::match_view::draw_crate(crate, pictures, list).has_value());
    CHECK(image_at(list, 1) == WorldImage{.key = SortKey{0xB0002},
                                          .x = px(76),
                                          .y = px(26),
                                          .image = ImageId{4},
                                          .source_right = 4,
                                          .source_bottom = 10,
                                          .blit_flags = 0});
    CHECK(pictures.drawn[0].string == "5");
    CHECK(pictures.drawn[0].slot == 6);
    CHECK(pictures.drawn[0].border == 6);
    crate.fuse_ms = 2999;
    REQUIRE(wh::renderer::match_view::draw_crate(crate, pictures, list).has_value());
    CHECK(pictures.drawn[1].slot == 0);
    CHECK(pictures.drawn[1].border == 6);
    crate.labels.frame_count = 30;
    REQUIRE(wh::renderer::match_view::draw_crate(crate, pictures, list).has_value());
    CHECK(pictures.drawn[2].border == 8);
    crate.drowned = true;
    REQUIRE(wh::renderer::match_view::draw_crate(crate, pictures, list).has_value());
    CHECK(list.records().size() == 7);
    crate.drowned = false;
    pictures.fail = TextImageError::NO_FONT;
    CHECK(wh::renderer::match_view::draw_crate(crate, pictures, list) ==
          std::unexpected(ObjectDrawError::TEXT_NO_FONT));
}

TEST_CASE("a crate past the view's edge is pointed at with its distance", "[objects][crate]") {
    wh::renderer::match_view::CratePointerScene crate{.x = px(1000),
                                                      .y = px(240),
                                                      .handle = 2,
                                                      .counted = true,
                                                      .view_x = px(320),
                                                      .view_y = px(240),
                                                      .view_width = 640,
                                                      .view_height = 480,
                                                      .logic_version = 200,
                                                      .background = 5,
                                                      .border = 6};
    FakePictures pictures;
    wh::renderer::DrawList list;
    REQUIRE(wh::renderer::match_view::draw_crate_pointer(crate, pictures, list).has_value());
    REQUIRE(list.records().size() == 2);
    CHECK(list.readable()[0] == 1);
    CHECK(list.readable()[1] == 1);
    // The edge is 128 pixels in: (512, 240); 488 pixels away, straight right.
    CHECK(sprite_at(list, 0) ==
          WorldSprite{.key = SortKey{0x108}, .x = px(480), .y = px(240), .sprite = 44, .phase = 0x4000});
    CHECK(pictures.drawn[0].string == "48");
    CHECK(image_at(list, 1) == WorldImage{.key = SortKey{0x108},
                                          .x = px(448),
                                          .y = px(240),
                                          .image = ImageId{3},
                                          .source_right = 8,
                                          .source_bottom = 10,
                                          .blit_flags = 0});

    for (const auto& [x, y] : {std::pair{-200, 240}, std::pair{320, -50}, std::pair{320, 700}}) {
        crate.x = px(x);
        crate.y = px(y);
        REQUIRE(wh::renderer::match_view::draw_crate_pointer(crate, pictures, list).has_value());
    }

    CHECK(list.records().size() == 8);
    CHECK(sprite_at(list, 2).x == px(160));
    CHECK(sprite_at(list, 4).y == px(160));
    CHECK(sprite_at(list, 6).y == px(320));

    crate.x = px(320);
    crate.y = px(240);
    REQUIRE(wh::renderer::match_view::draw_crate_pointer(crate, pictures, list).has_value());
    crate.x = px(1000);
    crate.counted = false;
    REQUIRE(wh::renderer::match_view::draw_crate_pointer(crate, pictures, list).has_value());
    CHECK(list.records().size() == 8);
    crate.every_crate = true;
    pictures.fail = TextImageError::NO_FONT;
    CHECK(wh::renderer::match_view::draw_crate_pointer(crate, pictures, list) ==
          std::unexpected(ObjectDrawError::TEXT_NO_FONT));
    CHECK(list.records().size() == 9);
}

TEST_CASE("a burning fire shakes toward its jitter and cools", "[objects][fire]") {
    const wh::renderer::match_view::FireScene fire{.x = px(10),
                                                   .y = px(20),
                                                   .heat = 0x8000,
                                                   .flicker = 0x1234,
                                                   .jitter_x = px(2),
                                                   .jitter_y = px(-2),
                                                   .key = 3,
                                                   .between_frames = 0x8000};
    wh::renderer::match_view::FireLook look;
    wh::renderer::DrawList list;
    wh::renderer::match_view::draw_fire(fire, look, list);
    CHECK(sprite_at(list, 0) ==
          WorldSprite{.key = SortKey{0x110003}, .x = px(11), .y = px(19), .sprite = 127, .phase = 0x1234});
}

TEST_CASE("a blown fire flies turned to its way", "[objects][fire]") {
    wh::renderer::match_view::FireScene fire{.x = px(10),
                                             .y = px(20),
                                             .speed_x = px(2),
                                             .speed_y = px(0),
                                             .blown = true,
                                             .key = 3,
                                             .wind = px(1),
                                             .gravity = Fixed::from_raw(0x8000),
                                             .between_frames = 0x10000};
    wh::renderer::match_view::FireLook look{.angle = 0x12345};
    wh::renderer::DrawList list;
    wh::renderer::match_view::draw_fire(fire, look, list);
    CHECK(look.angle == 0x4000);
    const WorldSprite& flying = sprite_at(list, 0);
    CHECK(flying.sprite == 123);
    CHECK(flying.phase == 0x4000);
    CHECK(flying.x == px(12));  // 12.69, floored as the queue keeps it
    CHECK(flying.y == px(20));  // 20.9

    fire.speed_x = px(0);
    fire.speed_y = px(0);
    look.angle = 0x12345;
    wh::renderer::match_view::draw_fire(fire, look, list);
    CHECK(look.angle == 0x12345);
    CHECK(sprite_at(list, 1).phase == 0x2345);
    CHECK(sprite_at(list, 1).sprite == 123);

    fire.speed_y = px(-2);  // straight up
    wh::renderer::match_view::draw_fire(fire, look, list);
    CHECK(look.angle == 0);
    fire.speed_y = px(0);
    fire.speed_x = px(20);
    wh::renderer::match_view::draw_fire(fire, look, list);
    CHECK(sprite_at(list, 3).sprite == 120);

    fire.speed_x = Fixed::from_raw(std::numeric_limits<std::int32_t>::min());  // its size wraps negative
    wh::renderer::match_view::draw_fire(fire, look, list);
    CHECK(sprite_at(list, 4).sprite == 123);
}

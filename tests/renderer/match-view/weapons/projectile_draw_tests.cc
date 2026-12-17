// SPDX-License-Identifier: GPL-3.0-or-later
// wh::renderer::match_view's projectiles: the shot's sprite by its spin mode,
// walkers and burrowers, the fuse over it, and the pointer when it leaves the
// map.
#include <wh/renderer/match_view/weapons/projectile_draw.hh>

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
using wh::renderer::match_view::ProjectileDrawError;
using wh::renderer::match_view::ProjectileLook;
using wh::renderer::match_view::ProjectileScene;
using wh::renderer::match_view::ProjectileText;
using wh::renderer::match_view::ShotSpin;
using wh::renderer::match_view::TextImageError;
using wh::renderer::match_view::TextRequest;
using wh::renderer::match_view::TextResult;

namespace {

namespace sim = wh::sim;

constexpr Fixed px(std::int32_t value) { return Fixed::from_int(value); }

class FakePictures final : public wh::renderer::match_view::ProjectilePictures {
public:
    std::expected<TextResult, TextImageError> render(ProjectileText text, const TextRequest& request) override {
        drawn.push_back({text, std::string(request.text), request.slot, request.border});

        if (fail) {
            return std::unexpected(*fail);
        }

        return TextResult{.image = ImageId{text == ProjectileText::FUSE ? 1U : 2U},
                          .width = static_cast<std::int32_t>(request.text.size()) * 4,
                          .height = 10};
    }

    struct Drawn {
        ProjectileText text;
        std::string string;
        std::int32_t slot;
        std::int32_t border;
    };

    std::vector<Drawn> drawn;
    std::optional<TextImageError> fail;
};

// A bazooka shell flying right and up.
ProjectileScene shell() {
    return {.x = px(100),
            .y = px(200),
            .speed_x = px(4),
            .speed_y = px(-4),
            .handle = 3,
            .direction = 1,
            .look = {.sprite = 50, .spin = ShotSpin::HEADING},
            .homing_look = {.sprite = 60, .spin = ShotSpin::ENTITY},
            .flight = sim::Flight::BALLISTIC,
            .fuse_ms = 3000,
            .fuse_shown_ms = 0,
            .water_level = 1000,
            .background = 5,
            .border = 6,
            .highlight = 8};
}

const WorldSprite& sprite_at(const wh::renderer::DrawList& list, std::size_t index) {
    return std::get<WorldSprite>(list.records()[index]);
}

std::int32_t phase_of(ProjectileScene shot, ProjectileLook& look) {
    FakePictures pictures;
    wh::renderer::DrawList list;
    REQUIRE(wh::renderer::match_view::draw_projectile(shot, look, pictures, list).has_value());
    return list.records().empty() ? -1 : std::get<WorldSprite>(list.records().back()).phase;
}

}  // namespace

TEST_CASE("a shell is drawn turned toward where it flies", "[weapons][projectile]") {
    ProjectileLook look;
    FakePictures pictures;
    wh::renderer::DrawList list;
    REQUIRE(wh::renderer::match_view::draw_projectile(shell(), look, pictures, list).has_value());
    REQUIRE(list.records().size() == 1);
    CHECK(list.readable()[0] == 0);
    CHECK(sprite_at(list, 0) ==
          WorldSprite{.key = SortKey{0x50007}, .x = px(100), .y = px(200), .sprite = 50, .phase = 0x2000});
    CHECK(look.phase == 0x2000);
    // Stopped, it keeps the way it last flew.
    ProjectileScene stopped = shell();
    stopped.speed_x = px(0);
    stopped.speed_y = px(0);
    CHECK(phase_of(stopped, look) == 0x2000);
    stopped.direction = -1;
    list.clear();
    REQUIRE(wh::renderer::match_view::draw_projectile(stopped, look, pictures, list).has_value());
    CHECK(sprite_at(list, 0).sprite == (0x40000 | 50));
}

TEST_CASE("a shot spins by its fuse, its own angle or its roll", "[weapons][projectile]") {
    ProjectileLook look;
    ProjectileScene shot = shell();
    shot.look.spin = ShotSpin::FUSE;
    shot.fuse_left_ms = 1500;
    CHECK(phase_of(shot, look) == 0x8000);
    shot.fuse_left_ms = 0;
    CHECK(phase_of(shot, look) == 0xFFFF);
    shot.fuse_left_ms = 4000;
    CHECK(phase_of(shot, look) == 0);
    shot.fuse_ms = 0;
    FakePictures pictures;
    wh::renderer::DrawList list;
    CHECK(wh::renderer::match_view::draw_projectile(shot, look, pictures, list) ==
          std::unexpected(ProjectileDrawError::FUSE_DIVIDE_FAULT));

    shot = shell();
    shot.homing_started = true;  // the second look: the entity's angle
    shot.angle = 0x1000;
    shot.spin = 0x2000;
    shot.between_frames = 0x8000;
    CHECK(phase_of(shot, look) == 0x1000);
    shot.targetable = true;
    CHECK(phase_of(shot, look) == 0x2000);
    shot.settle_hold = true;
    CHECK(phase_of(shot, look) == 0x1000);

    shot = shell();
    shot.look.spin = ShotSpin::ROLL;
    shot.speed_x = px(-5);
    list.clear();
    REQUIRE(wh::renderer::match_view::draw_projectile(shot, look, pictures, list).has_value());
    CHECK(sprite_at(list, 0).sprite == (0x40000 | 52));  // 2.5 rounds to 2, mirrored by its run
    shot.speed_x = px(20);
    shot.direction = -1;
    list.clear();
    REQUIRE(wh::renderer::match_view::draw_projectile(shot, look, pictures, list).has_value());
    CHECK(sprite_at(list, 0).sprite == 53);
    shot.look.spin = static_cast<ShotSpin>(7);
    list.clear();
    REQUIRE(wh::renderer::match_view::draw_projectile(shot, look, pictures, list).has_value());
    CHECK(sprite_at(list, 0).sprite == (0x40000 | 50));
}

TEST_CASE("an alternate or drowned shot changes its sprite", "[weapons][projectile]") {
    ProjectileLook look;
    FakePictures pictures;
    wh::renderer::DrawList list;
    ProjectileScene shot = shell();
    shot.alternate = true;
    shot.alternate_sprite = 47;
    REQUIRE(wh::renderer::match_view::draw_projectile(shot, look, pictures, list).has_value());
    CHECK(sprite_at(list, 0).sprite == 47);
    shot.halve_impulse = true;
    REQUIRE(wh::renderer::match_view::draw_projectile(shot, look, pictures, list).has_value());
    CHECK(sprite_at(list, 1) ==
          WorldSprite{.key = SortKey{0x50007}, .x = px(100), .y = px(200), .sprite = 0x284, .phase = 0});
    shot.halve_impulse = false;
    shot.drowned = true;
    REQUIRE(wh::renderer::match_view::draw_projectile(shot, look, pictures, list).has_value());
    CHECK(sprite_at(list, 2).sprite == 0x284);
}

TEST_CASE("the fuse is shown under its threshold or with the precise readouts", "[weapons][projectile]") {
    ProjectileLook look;
    FakePictures pictures;
    wh::renderer::DrawList list;
    ProjectileScene shot = shell();
    shot.fuse_left_ms = 3500;
    shot.fuse_shown_ms = 5000;
    REQUIRE(wh::renderer::match_view::draw_projectile(shot, look, pictures, list).has_value());
    REQUIRE(list.records().size() == 2);
    CHECK(list.readable()[0] == 1);
    CHECK(list.readable()[1] == 0);
    CHECK(std::get<WorldImage>(list.records()[0]) == WorldImage{.key = SortKey{0x50006},
                                                                .x = px(82),
                                                                .y = px(182),
                                                                .image = ImageId{1},
                                                                .source_right = 4,
                                                                .source_bottom = 10,
                                                                .blit_flags = 0});
    CHECK(pictures.drawn[0].string == "4");
    CHECK(pictures.drawn[0].slot == 6);
    shot.fuse_left_ms = 2001;
    shot.frame_count = 25;
    REQUIRE(wh::renderer::match_view::draw_projectile(shot, look, pictures, list).has_value());
    CHECK(pictures.drawn[1].slot == 0);
    CHECK(pictures.drawn[1].border == 8);
    shot.frame_count = 0;
    shot.fuse_labels = true;
    shot.fuse_shown_ms = 0;
    REQUIRE(wh::renderer::match_view::draw_projectile(shot, look, pictures, list).has_value());
    CHECK(pictures.drawn[2].string == "2.00");
    CHECK(pictures.drawn[2].border == 6);
    shot.fuse_labels = false;
    REQUIRE(wh::renderer::match_view::draw_projectile(shot, look, pictures, list).has_value());
    shot.fuse_labels = true;
    shot.drowned = true;
    REQUIRE(wh::renderer::match_view::draw_projectile(shot, look, pictures, list).has_value());
    CHECK(pictures.drawn.size() == 3);
    shot.drowned = false;
    pictures.fail = TextImageError::NO_FONT;
    CHECK(wh::renderer::match_view::draw_projectile(shot, look, pictures, list) ==
          std::unexpected(ProjectileDrawError::TEXT_NO_FONT));
    pictures.fail = TextImageError::FONT_SLOT_OUT_OF_TABLE;
    CHECK(wh::renderer::match_view::draw_projectile(shot, look, pictures, list) ==
          std::unexpected(ProjectileDrawError::TEXT_FONT_OUT_OF_TABLE));

    CHECK(wh::renderer::match_view::projectile_fuse_text(1234, true) == "1.23");
    CHECK(wh::renderer::match_view::projectile_fuse_text(1234, false) == "2");
    CHECK(wh::renderer::match_view::projectile_fuse_text(-1234, true) == "-1.-23");
}

TEST_CASE("a walker walks, rests lifted and drowns", "[weapons][projectile]") {
    ProjectileLook look;
    FakePictures pictures;
    wh::renderer::DrawList list;
    ProjectileScene sheep = shell();
    sheep.flight = sim::Flight::WALKING;
    sheep.walk_phase = sim::WalkPhase::FLYING;
    sheep.heading = 0x1234;
    sheep.walk_sprites = {70, 71};
    sheep.frame = 5;
    REQUIRE(wh::renderer::match_view::draw_projectile(sheep, look, pictures, list).has_value());
    CHECK(sprite_at(list, 0) ==
          WorldSprite{.key = SortKey{0x50007}, .x = px(100), .y = px(200), .sprite = 70, .phase = 0x1234});
    CHECK(look.phase == 0x1234);
    sheep.frame = 10;
    REQUIRE(wh::renderer::match_view::draw_projectile(sheep, look, pictures, list).has_value());
    CHECK(sprite_at(list, 1).sprite == 71);
    sheep.water_level = 200;  // at the water: underwater
    sheep.walk_sprites = {14, 15};
    REQUIRE(wh::renderer::match_view::draw_projectile(sheep, look, pictures, list).has_value());
    CHECK(sprite_at(list, 2).sprite == 0x275);

    sheep.water_level = 1000;
    sheep.walk_phase = sim::WalkPhase::LANDED;
    sheep.walk_lift = -3;
    REQUIRE(wh::renderer::match_view::draw_projectile(sheep, look, pictures, list).has_value());
    CHECK(sprite_at(list, 3).y == px(197));

    sheep.drowned = true;
    sheep.frame = 25;
    sheep.direction = -1;
    sheep.look.sprite = 45;
    REQUIRE(wh::renderer::match_view::draw_projectile(sheep, look, pictures, list).has_value());
    CHECK(sprite_at(list, 4) ==
          WorldSprite{.key = SortKey{0x50007}, .x = px(100), .y = px(200), .sprite = 0x40283, .phase = 0x8000});
    sheep.direction = 1;
    REQUIRE(wh::renderer::match_view::draw_projectile(sheep, look, pictures, list).has_value());
    CHECK(sprite_at(list, 5).sprite == 0x283);
}

TEST_CASE("a burrower digs through its sprites, turned to its run", "[weapons][projectile]") {
    ProjectileLook look;
    FakePictures pictures;
    wh::renderer::DrawList list;
    ProjectileScene mole = shell();
    mole.flight = sim::Flight::BURROWING;
    mole.dig_sprites = {80, 81, 82, 83};
    mole.speed_x = px(-4);
    mole.speed_y = px(0);
    REQUIRE(wh::renderer::match_view::draw_projectile(mole, look, pictures, list).has_value());
    CHECK(sprite_at(list, 0).sprite == 80);
    CHECK(sprite_at(list, 0).phase == 0x8000);  // twice a quarter turn
    CHECK(look.phase == 0x8000);
    mole.digging = true;

    for (const auto& [frame, sprite] : {std::pair{0U, 81U}, std::pair{3U, 82U}, std::pair{6U, 83U}}) {
        mole.frame = frame;
        list.clear();
        REQUIRE(wh::renderer::match_view::draw_projectile(mole, look, pictures, list).has_value());
        CHECK(sprite_at(list, 0).sprite == sprite);
    }

    mole.frame = static_cast<std::uint32_t>(-3);  // a negative count keeps its sprite
    list.clear();
    REQUIRE(wh::renderer::match_view::draw_projectile(mole, look, pictures, list).has_value());
    CHECK(sprite_at(list, 0).sprite == 50);
    mole.speed_y = px(4);
    mole.speed_x = px(0);
    list.clear();
    REQUIRE(wh::renderer::match_view::draw_projectile(mole, look, pictures, list).has_value());
    CHECK(sprite_at(list, 0).phase == 0xFFFF);  // twice a half turn, held at full
    CHECK(look.phase == 0x10000);
}

TEST_CASE("a shot off the map is pointed at from 48 pixels in", "[weapons][projectile]") {
    wh::renderer::match_view::ProjectilePointerScene shot{.x = px(500),
                                                          .y = px(-100),
                                                          .speed_x = px(0),
                                                          .speed_y = px(-3),
                                                          .handle = 2,
                                                          .team = 1,
                                                          .team_marker = 4,
                                                          .map_left = px(0),
                                                          .map_right = px(1000),
                                                          .map_top = px(0),
                                                          .logic_version = 200,
                                                          .background = 5,
                                                          .border = 6};
    FakePictures pictures;
    wh::renderer::DrawList list;
    REQUIRE(wh::renderer::match_view::draw_projectile_pointer(shot, pictures, list).has_value());
    REQUIRE(list.records().size() == 2);
    CHECK(list.readable()[0] == 1);
    CHECK(list.readable()[1] == 1);
    // Up: atan2(0, 3) = 0, faced back half a turn.
    CHECK(sprite_at(list, 0) ==
          WorldSprite{.key = SortKey{0x50009}, .x = px(500), .y = px(48), .sprite = 36, .phase = 0x8000});
    CHECK(pictures.drawn[0].string == "14");
    CHECK(std::get<WorldImage>(list.records()[1]) == WorldImage{.key = SortKey{0xD0008},
                                                                .x = px(500),
                                                                .y = px(80),
                                                                .image = ImageId{2},
                                                                .source_right = 8,
                                                                .source_bottom = 10,
                                                                .blit_flags = 0});
    shot.team = 0;
    shot.x = px(-200);
    shot.y = px(100);
    shot.speed_y = px(0);  // still: no way back
    list.clear();
    REQUIRE(wh::renderer::match_view::draw_projectile_pointer(shot, pictures, list).has_value());
    REQUIRE(list.records().size() == 1);
    CHECK(std::get<WorldImage>(list.records()[0]).x == px(48));
    shot.x = px(1200);
    shot.speed_x = px(2);  // flying right, its marker faces back left
    list.clear();
    REQUIRE(wh::renderer::match_view::draw_projectile_pointer(shot, pictures, list).has_value());
    CHECK(std::get<WorldImage>(list.records()[0]).x == px(920));
    shot.x = px(500);
    list.clear();
    REQUIRE(wh::renderer::match_view::draw_projectile_pointer(shot, pictures, list).has_value());
    CHECK(list.records().empty());
    shot.y = px(-1);
    pictures.fail = TextImageError::NO_FONT;
    CHECK(wh::renderer::match_view::draw_projectile_pointer(shot, pictures, list) ==
          std::unexpected(ProjectileDrawError::TEXT_NO_FONT));
}

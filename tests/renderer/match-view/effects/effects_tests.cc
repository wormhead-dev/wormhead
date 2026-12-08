// SPDX-License-Identifier: GPL-3.0-or-later
// wh::renderer::match_view::Effects: bubbles, embers and puffs under the (0,
// 24) listener, moved each step in the order they were made, drawn between
// steps.
#include <wh/renderer/match_view/effects/effects.hh>

#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <expected>
#include <map>
#include <utility>
#include <variant>
#include <vector>

using wh::math::Fixed;
using wh::renderer::SortKey;
using wh::renderer::WorldSprite;
using wh::renderer::match_view::Bubble;
using wh::renderer::match_view::Effects;
using wh::renderer::match_view::Ember;
using wh::renderer::match_view::Puff;
using wh::renderer::match_view::PuffStart;
using wh::renderer::match_view::SoundRequest;

namespace {

constexpr Fixed px(std::int32_t value) { return Fixed::from_int(value); }

constexpr std::uint32_t SEED = 12345;
constexpr std::int32_t WATER = 100;

std::uint32_t lcg(std::uint32_t value) { return (value * 1664525U) + 1013904223U; }

// Bits 16..47 of the signed product.
std::int32_t scaled(std::int32_t a, std::int32_t b) {
    return static_cast<std::int32_t>((static_cast<std::int64_t>(a) * b) >> 16);
}

// A speed nudged by a generator half-word about 0, then damped.
std::int32_t jittered(std::int32_t speed, std::uint32_t half_word, std::int32_t damping) {
    return scaled(static_cast<std::int32_t>(half_word) + speed - 0x8000, damping);
}

std::vector<WorldSprite> drawn(const Effects& effects, std::int32_t between_steps) {
    wh::renderer::DrawList list;
    effects.draw(between_steps, WATER, list);
    std::vector<WorldSprite> sprites;

    for (const auto& record : list.records()) {
        sprites.push_back(std::get<WorldSprite>(record));
    }

    return sprites;
}

PuffStart puff_at(std::int32_t age_step) {
    return {.key = SortKey{0x80065},
            .x = px(10),
            .y = px(20),
            .speed_x = px(1),
            .speed_y = px(-1),
            .sprite = 600,
            .age_step = age_step};
}

}  // namespace

TEST_CASE("a bubble starts at or below the water, while fewer than 96 rise", "[effects]") {
    Effects effects(SEED);
    CHECK_FALSE(effects.add_bubble({.y = px(WATER - 1), .size = 1}, WATER));
    REQUIRE(effects.add_bubble({.x = px(5), .y = px(WATER), .speed_x = px(1), .speed_y = px(2), .size = 2}, WATER));
    const auto& bubble = std::get<Bubble>(effects.effects()[0]);
    CHECK(bubble == Bubble{.x = px(5),
                           .y = px(WATER),
                           .speed_x = px(1),
                           .speed_y = px(2),
                           .rise = Fixed::from_raw((2 * 0x9999) + 0x6667),
                           .phase = 0,
                           .sprite = 624});

    for (int more = 1; more < 96; ++more) {
        REQUIRE(effects.add_bubble({.y = px(200), .size = 1}, WATER));
    }

    CHECK(effects.bubbles() == 96);
    CHECK_FALSE(effects.add_bubble({.y = px(200), .size = 1}, WATER));
}

TEST_CASE("a bubble rises, wobbles by the generator and goes at the water", "[effects]") {
    Effects effects(SEED);
    REQUIRE(effects.add_bubble({.x = px(5), .y = px(150), .speed_x = px(1), .speed_y = px(-2), .size = 3}, WATER));
    REQUIRE(effects.tick({.water_line = WATER}).empty());
    const std::uint32_t drawn_random = lcg(SEED);
    CHECK(effects.random() == drawn_random);
    const auto& bubble = std::get<Bubble>(effects.effects()[0]);
    const std::int32_t rise = (3 * 0x9999) + 0x6667;
    CHECK(bubble.x == px(6));
    CHECK(bubble.y == px(148));
    CHECK(bubble.speed_x.raw() == jittered(px(1).raw(), drawn_random >> 16, 0xCCCC));
    CHECK(bubble.speed_y.raw() == jittered(px(-2).raw() - scaled(0x4CCC, rise), drawn_random & 0xFFFF, 0xCCCC));
    CHECK(bubble.phase == 0x189);

    // One that reaches the water line goes, and its slot is closed.
    Effects surfacing(SEED);
    REQUIRE(surfacing.add_bubble({.y = px(WATER + 1), .speed_y = px(-1), .size = 1}, WATER));
    REQUIRE(surfacing.tick({.water_line = WATER}).empty());
    CHECK(surfacing.effects().empty());
    CHECK(surfacing.bubbles() == 0);
}

TEST_CASE("a bubble is drawn ahead while under the water", "[effects]") {
    Effects effects(SEED);
    REQUIRE(
        effects.add_bubble({.x = px(5), .y = px(WATER + 2), .speed_x = px(2), .speed_y = px(-2), .size = 1}, WATER));
    const std::vector<WorldSprite> half = drawn(effects, 0x8000);
    REQUIRE(half.size() == 1);
    CHECK(half[0] ==
          WorldSprite{.key = SortKey{0x150000}, .x = px(6), .y = px(WATER + 1), .sprite = 623, .phase = 0xC4});
    CHECK(drawn(effects, 0x10000).empty());  // at the line
}

TEST_CASE("an ember falls, ages and leaves a puff for each whole of a twentieth of its speed", "[effects]") {
    Effects effects(SEED);
    REQUIRE(effects.add_ember(
        {.x = px(10), .y = px(20), .speed_x = px(12), .speed_y = px(6), .sprite = 700, .age_step = 0x1000}));
    CHECK(std::get<Ember>(effects.effects()[0]).trail_step == 15 * 0x1000);
    REQUIRE(effects.tick({.water_line = WATER, .gravity = px(2)}).empty());
    // |12| + |8| = 20 pixels: a trail of exactly 1.0, so one puff.
    REQUIRE(effects.effects().size() == 2);
    const auto& ember = std::get<Ember>(effects.effects()[0]);
    CHECK(ember.x == px(22));
    CHECK(ember.y == px(26));
    CHECK(ember.speed_y == px(8));
    CHECK(ember.age == 0x1000);
    CHECK(ember.trail == 0);
    CHECK(ember.trail_step == 0x10000);
    const std::uint32_t for_puff = lcg(SEED);
    const auto& puff = std::get<Puff>(effects.effects()[1]);
    CHECK(puff.key == SortKey{0x80065});
    CHECK(puff.sprite == 0x267);  // age 0x1000 * 3 has no whole part
    const std::int32_t age_step = static_cast<std::int32_t>((for_puff & 0xFFFF) / 100) + 0x666;
    CHECK(puff.age_step == age_step);
    // The puff, made during the step, moved on in it too.
    CHECK(puff.age == age_step);
    CHECK(effects.random() == lcg(for_puff));
    CHECK(effects.puffs() == 1);
    CHECK(effects.embers() == 1);
}

TEST_CASE("an ember's puffs stop at 48, the trail still spent", "[effects]") {
    Effects effects(SEED);

    for (int puff = 0; puff < 48; ++puff) {
        REQUIRE(effects.add_puff(puff_at(0x100)));
    }

    CHECK_FALSE(effects.add_puff(puff_at(0x100)));
    REQUIRE(effects.add_ember({.speed_x = px(40), .sprite = 700, .age_step = 0x1000}));
    effects.tick({.water_line = WATER});
    CHECK(effects.puffs() == 48);
    CHECK(std::get<Ember>(effects.effects()[48]).trail == 0);
    // A ring's puff has no limit.
    effects.add_ring_puff(puff_at(0x100));
    CHECK(effects.puffs() == 49);
}

TEST_CASE("an ember goes at age 1.0, or splashes at the water", "[effects]") {
    Effects aged(SEED);
    REQUIRE(aged.add_ember({.sprite = 700, .age_step = 0x10000}));
    CHECK(aged.tick({.water_line = WATER}).empty());
    CHECK(aged.effects().empty());
    CHECK(aged.embers() == 0);

    Effects falling(SEED);
    REQUIRE(falling.add_ember({.x = px(3), .y = px(WATER - 1), .speed_x = px(1), .speed_y = px(1), .age_step = 1}));
    const std::vector<SoundRequest> sounds = falling.tick({.water_line = WATER});
    CHECK(sounds ==
          std::vector<SoundRequest>{
              {.sound = 0x37, .priority = 1, .pitch = 0x20000, .volume = 0x10000, .x = px(4), .y = px(WATER)}});
    CHECK(falling.effects().empty());

    for (int ember = 0; ember < 24; ++ember) {
        REQUIRE(falling.add_ember({.age_step = 1}));
    }

    CHECK_FALSE(falling.add_ember({.age_step = 1}));
}

TEST_CASE("an ember is drawn ahead while young and above the water", "[effects]") {
    Effects effects(SEED);
    REQUIRE(effects.add_ember(
        {.x = px(10), .y = px(WATER - 2), .speed_x = px(2), .speed_y = px(2), .sprite = 700, .age_step = 0x8000}));
    const std::vector<WorldSprite> half = drawn(effects, 0x8000);
    REQUIRE(half.size() == 1);
    CHECK(half[0] ==
          WorldSprite{.key = SortKey{0x90000}, .x = px(11), .y = px(WATER - 1), .sprite = 700, .phase = 0x4000});
    CHECK(drawn(effects, 0x10000).empty());  // at the water
    Effects old(SEED);
    REQUIRE(old.add_ember({.sprite = 700, .age_step = 0x10000}));
    CHECK(drawn(old, 0x10000).empty());  // spent
}

TEST_CASE("a puff drifts, rises, is damped and goes at age 1.0", "[effects]") {
    Effects effects(SEED);
    REQUIRE(effects.add_puff(puff_at(0x8000)));
    effects.tick({.water_line = WATER});
    const auto& puff = std::get<Puff>(effects.effects()[0]);
    const std::uint32_t drawn_random = lcg(SEED);
    CHECK(puff.x == px(11));
    CHECK(puff.y == px(19));
    CHECK(puff.speed_x.raw() == jittered(px(1).raw(), drawn_random >> 16, 0xF333));
    CHECK(puff.speed_y.raw() == jittered(px(-1).raw() - 0x2666, drawn_random & 0xFFFF, 0xF333));
    CHECK(puff.age == 0x8000);
    effects.tick({.water_line = WATER});
    CHECK(effects.effects().empty());
    CHECK(effects.puffs() == 0);
}

TEST_CASE("a puff is drawn ahead while young", "[effects]") {
    Effects effects(SEED);
    REQUIRE(effects.add_puff(puff_at(0x8000)));
    const std::vector<WorldSprite> half = drawn(effects, 0x8000);
    REQUIRE(half.size() == 1);
    CHECK(half[0] ==
          WorldSprite{
              .key = SortKey{0x80065}, .x = px(10), .y = px(19), .sprite = 600, .phase = 0x4000});  // whole pixels
    CHECK(drawn(effects, 0x20000).empty());
}

namespace {

// Each popup's picture: what it was asked for, or a refusal.
class Pictures final : public wh::renderer::match_view::PopupPictureStore {
public:
    class Picture final : public wh::renderer::match_view::PopupPicture {
    public:
        std::expected<wh::renderer::match_view::TextResult, wh::renderer::match_view::TextImageError> render(
            const wh::renderer::match_view::TextRequest& /*request*/) override {
            if (fail) {
                return std::unexpected(wh::renderer::match_view::TextImageError::NO_FONT);
            }

            return wh::renderer::match_view::TextResult{.image = wh::renderer::ImageId{9}, .width = 8, .height = 6};
        }

        bool fail = false;
    };

    wh::renderer::match_view::PopupPicture& popup(std::uint32_t picture, std::int32_t face) override {
        asked.emplace_back(picture, face);
        return pictures[picture];
    }

    void forget_popup(std::uint32_t picture) override { pictures.erase(picture); }

    std::vector<std::pair<std::uint32_t, std::int32_t>> asked;
    std::map<std::uint32_t, Picture> pictures;
};

}  // namespace

TEST_CASE("a score popup moves on the effects' generator in its place among them and draws through its picture",
          "[effects]") {
    Effects effects(SEED);
    REQUIRE(effects.add_bubble({.x = px(10), .y = px(200), .speed_x = {}, .speed_y = {}, .size = 1}, WATER));
    effects.add_popup({.text = "7", .x = px(20), .y = px(150), .slot = 2, .handle = 1, .face = 1, .picture = 4});
    REQUIRE(effects.effects().size() == 2);
    // Each moves on with a draw, the popup after the bubble; it counts as no
    // bubble, ember or puff.
    static_cast<void>(effects.tick({.water_line = WATER}));
    CHECK(effects.random() == lcg(lcg(SEED)));
    CHECK(effects.bubbles() == 1);
    CHECK(effects.effects().size() == 2);
    // Drawn without pictures, the popup is left out.
    wh::renderer::DrawList plain;
    effects.draw(0, WATER, plain);
    CHECK(plain.records().size() == 1);
    // With them, after the bubble, through its own picture in its face.
    Pictures pictures;
    wh::renderer::DrawList list;
    CHECK_FALSE(effects.draw(0, WATER, {.background = 5, .border = 6}, pictures, list).has_value());
    REQUIRE(list.records().size() == 2);
    CHECK(std::holds_alternative<WorldSprite>(list.records()[0]));
    CHECK(std::get<wh::renderer::WorldImage>(list.records()[1]).key == SortKey{0x150002});
    CHECK(pictures.asked == std::vector<std::pair<std::uint32_t, std::int32_t>>{{4U, 1}});
    // Refused, the first refusal is told and the rest still drawn.
    effects.add_popup({.text = "8", .y = px(150), .picture = 5});
    pictures.pictures[4].fail = true;
    pictures.pictures[5].fail = true;
    wh::renderer::DrawList refused;
    CHECK(effects.draw(0, WATER, {}, pictures, refused) == wh::renderer::match_view::TextImageError::NO_FONT);
    CHECK(refused.records().size() == 1);
    // At the water line a popup goes.
    Effects sunk(SEED);
    sunk.add_popup({.text = "1", .y = px(WATER)});
    static_cast<void>(sunk.tick({.water_line = WATER}));
    CHECK(sunk.effects().empty());
    CHECK(sunk.puffs() == 0);
}

// SPDX-License-Identifier: GPL-3.0-or-later
// wh::renderer::match_view's starts for the embers, the rings of smoke and the
// explosion's flashes and word, picked from a copy of the match's secondary
// generator.
#include <wh/math/angle.hh>
#include <wh/math/random.hh>
#include <wh/renderer/match_view/effects/thrown_effects.hh>

#include <catch2/catch_test_macros.hpp>

#include <cstddef>
#include <cstdint>
#include <vector>

using wh::math::Fixed;
using wh::renderer::SortKey;
using wh::renderer::match_view::chip_start;
using wh::renderer::match_view::ChipStart;
using wh::renderer::match_view::ember_starts;
using wh::renderer::match_view::PoolSprite;
using wh::renderer::match_view::shed_sprites;
using wh::renderer::match_view::smoke_starts;
using wh::sim::BlastKind;
using wh::sim::ChipThrown;
using wh::sim::EmbersThrown;
using wh::sim::ParticlesShed;
using wh::sim::SmokeThrown;

namespace {

constexpr std::uint32_t SEED = 0x1234;

std::int32_t low(std::uint32_t drawn) { return static_cast<std::int32_t>(drawn & 0xFFFF); }

SmokeThrown smoke(BlastKind kind, std::int32_t size, std::int32_t word = SmokeThrown::NO_WORD) {
    return {.kind = kind,
            .x = Fixed::from_int(100),
            .y = Fixed::from_int(200),
            .size = size,
            .secondary_random = SEED,
            .word = word};
}

std::vector<std::uint32_t> sprites_of(const std::vector<PoolSprite>& sprites) {
    std::vector<std::uint32_t> ids;
    ids.reserve(sprites.size());

    for (const PoolSprite& sprite : sprites) {
        ids.push_back(sprite.sprite);
    }

    return ids;
}

}  // namespace

TEST_CASE("an ember's speeds, facing and ageing come from four draws", "[thrown-effects]") {
    const EmbersThrown thrown{
        .x = Fixed::from_int(10), .y = Fixed::from_int(20), .count = 2, .scale = 0x50002, .secondary_random = SEED};
    const auto starts = ember_starts(thrown);
    REQUIRE(starts.size() == 2);
    wh::math::Lcg random(SEED);

    for (const auto& start : starts) {
        const std::int64_t drift = low(random.next()) - 0x8000;
        const std::int64_t lift = low(random.next()) - 0x18000;
        const bool left = low(random.next()) < 0x8000;
        const std::int32_t ageing = low(random.next()) / 40 + 0x28F;
        CHECK(start.x == Fixed::from_int(10));
        CHECK(start.y == Fixed::from_int(20));
        CHECK(start.speed_x.raw() == static_cast<std::int32_t>((drift * 0x50002) >> 16));
        CHECK(start.speed_y.raw() == static_cast<std::int32_t>((lift * 0x50002) >> 16));
        CHECK(start.sprite == (left ? 0x40054U : 0x54U));
        CHECK(start.age_step == ageing);
    }
}

TEST_CASE("no more embers are made than the effects could keep", "[thrown-effects]") {
    CHECK(ember_starts({.count = 100, .scale = 0x10000}).size() == 24);
    CHECK(ember_starts({.count = -1}).empty());
}

TEST_CASE("two rings of puffs fly out evenly round the explosion", "[thrown-effects]") {
    // A size of 55: eight puffs a ring; the inner ring starts 1 out at a
    // speed of 2, the outer at the middle at a speed of 4.
    const auto starts = smoke_starts(smoke(BlastKind::PUFF, 55), false);
    REQUIRE(starts.puffs.size() == 16);
    CHECK(starts.sprites.empty());
    wh::math::Lcg random(SEED);

    for (std::size_t index = 0; index < starts.puffs.size(); ++index) {
        const auto& puff = starts.puffs[index];
        const bool inner = index < 8;
        const auto at = static_cast<std::int32_t>(index % 8);
        const wh::math::Angle angle{static_cast<std::uint16_t>((0x8000 + at * 0x10000) / 8)};
        const std::int32_t across = wh::math::cosine(angle).raw();
        const std::int32_t down = wh::math::sine(angle).raw();
        const std::int32_t reach = inner ? 1 : 0;
        const std::int32_t speed = inner ? 2 : 4;
        CHECK(puff.key == SortKey{(at * 8) % 32 + 0x80001});
        CHECK(puff.x.raw() == Fixed::from_int(100).raw() + reach * across);
        CHECK(puff.y.raw() == Fixed::from_int(200).raw() + reach * down);
        CHECK(puff.speed_x.raw() == speed * across);
        CHECK(puff.speed_y.raw() == speed * down);
        CHECK(puff.sprite == 611U);
        CHECK(puff.age_step == low(random.next()) / 100 + (inner ? 1638 : 983));
    }
}

TEST_CASE("the puffs grow with the explosion, and a size below -20 has none", "[thrown-effects]") {
    CHECK(smoke_starts(smoke(BlastKind::PUFF, 29), false).puffs.front().sprite == 609U);
    CHECK(smoke_starts(smoke(BlastKind::PUFF, 30), false).puffs.front().sprite == 610U);
    CHECK(smoke_starts(smoke(BlastKind::PUFF, 44), false).puffs.front().sprite == 610U);
    CHECK(smoke_starts(smoke(BlastKind::PUFF, -40), false).puffs.empty());
}

TEST_CASE("a kind 1 explosion flashes twice, larger as it grows, and from 40 shows its word", "[thrown-effects]") {
    CHECK(sprites_of(smoke_starts(smoke(BlastKind::PLAIN, 39), false).sprites) == std::vector<std::uint32_t>{600, 604});
    CHECK(sprites_of(smoke_starts(smoke(BlastKind::PLAIN, 40, 3), false).sprites) ==
          std::vector<std::uint32_t>{601, 605, 599});
    CHECK(sprites_of(smoke_starts(smoke(BlastKind::PLAIN, 60, 0), false).sprites) ==
          std::vector<std::uint32_t>{602, 606, 596});
    CHECK(sprites_of(smoke_starts(smoke(BlastKind::PLAIN, 80, 1), false).sprites) ==
          std::vector<std::uint32_t>{603, 607, 597});
    // A word the bags could not give is left out.
    CHECK(sprites_of(smoke_starts(smoke(BlastKind::PLAIN, 40), false).sprites) == std::vector<std::uint32_t>{601, 605});

    const auto starts = smoke_starts(smoke(BlastKind::PLAIN, 40, 3), false);
    const PoolSprite& flash = starts.sprites[0];
    CHECK(flash == PoolSprite{.key = SortKey{0x80000},
                              .x = Fixed::from_int(100),
                              .y = Fixed::from_int(200),
                              .frame = 0,
                              .last_frame = 0x10000,
                              .frame_step = 6553,
                              .sprite = 601});
    CHECK_FALSE(starts.sprites[0].readable);
    CHECK_FALSE(starts.sprites[1].readable);
    CHECK(starts.sprites[2].readable);
    CHECK(starts.sprites[1].frame_step == 3276);
    CHECK(starts.sprites[2].frame_step == 2621);
    CHECK(starts.sprites[2].key == SortKey{0x80000});
    // The frontend may draw the word above the match.
    CHECK(smoke_starts(smoke(BlastKind::PLAIN, 40, 3), true).sprites[2].key == SortKey{0x40000});
    CHECK(smoke_starts(smoke(BlastKind::PLAIN, 40, 3), true).sprites[2].readable);
}

TEST_CASE("kinds 2 to 5 throw one sprite each, and other kinds none", "[thrown-effects]") {
    const auto spark = smoke_starts(smoke(BlastKind::SHOTGUN, 10), false).sprites;
    REQUIRE(spark.size() == 1);
    CHECK(spark[0].sprite == 116U);
    CHECK(spark[0].frame_step == 1310);

    for (const BlastKind kind : {BlastKind::MINIGUN, BlastKind::HANDGUN, BlastKind::UZI}) {
        const auto puff = smoke_starts(smoke(kind, 10), false).sprites;
        REQUIRE(puff.size() == 1);
        CHECK(puff[0].sprite == 114U);
        CHECK(puff[0].frame_step == 6553);
    }

    CHECK(smoke_starts(smoke(static_cast<BlastKind>(6), 10), false).sprites.empty());
}

TEST_CASE("a hit worm's particles fly out across the line from the explosion", "[thrown-effects]") {
    const ParticlesShed shed{.x = Fixed::from_int(100),
                             .y = Fixed::from_int(50),
                             .dx = Fixed::from_raw(0x8000),
                             .dy = Fixed::from_raw(-0xDDB3),
                             .hit = 40,
                             .spread = 2,
                             .jitter = true,
                             .second_sprite = false,
                             .gravity = 0x1000,
                             .match_random = SEED,
                             .frame = 77};
    const auto sprites = shed_sprites(shed);
    REQUIRE(sprites.size() == 5);
    wh::math::MatchRandom random(SEED);
    const std::int64_t speed = (std::int64_t{40} << 16) / 20 + 0x20000;

    for (std::size_t index = 0; index < sprites.size(); ++index) {
        const PoolSprite& sprite = sprites[index];
        const std::int32_t across = static_cast<std::int32_t>(index) - 2;
        const std::int32_t jitter_y = 2 * low(random.next(77)) - 0x10000;
        const std::int32_t jitter_x = 2 * low(random.next(77)) - 0x10000;
        const std::int32_t ageing = low(random.next(77)) / 100 + 1966;
        const std::int32_t down = low(random.next(77));
        const std::int32_t sideways = low(random.next(77));
        CHECK(sprite.key == SortKey{0x80000});
        CHECK(sprite.x.raw() == Fixed::from_int(100).raw() + sideways - (2 * -0xDDB3 * across + 0x8000));
        CHECK(sprite.y.raw() == Fixed::from_int(50).raw() + down + (2 * 0x8000 * across) - 0x8000);
        CHECK(sprite.speed_x.raw() == jitter_x + static_cast<std::int32_t>((speed * 0x8000) >> 16));
        CHECK(sprite.speed_y.raw() == jitter_y + static_cast<std::int32_t>((speed * -0xDDB3) >> 16));
        CHECK(sprite.accel_x.raw() == 0);
        CHECK(sprite.accel_y.raw() == 0x1000);
        CHECK(sprite.last_frame == 0x10000);
        CHECK(sprite.frame_step == ageing);
        CHECK(sprite.sprite == 118U);
    }
}

TEST_CASE("an old match's particles draw no jitter and age slower; the variant is sprite 119", "[thrown-effects]") {
    ParticlesShed shed{.hit = 20, .spread = 0, .jitter = false, .second_sprite = true, .match_random = SEED};
    const auto sprites = shed_sprites(shed);
    REQUIRE(sprites.size() == 1);
    wh::math::MatchRandom random(SEED);
    CHECK(sprites[0].frame_step == low(random.next(0)) / 100 + 3276);
    CHECK(sprites[0].sprite == 119U);
    CHECK(sprites[0].speed_x.raw() == 0);
    // No more than the pool holds, and none for a negative spread.
    shed.spread = 1000;
    CHECK(shed_sprites(shed).size() == 64);
    shed.spread = -1;
    CHECK(shed_sprites(shed).empty());
}

TEST_CASE("a walking worm's dust lasts by its rate; a running one's a 25th a step", "[thrown-effects]") {
    using wh::renderer::match_view::dust_sprite;
    const PoolSprite walk =
        dust_sprite({.running = false, .x = Fixed::from_int(10), .y = Fixed::from_int(20), .rate = 0x8000});
    CHECK(walk == PoolSprite{.key = SortKey{0xE0000},
                             .x = Fixed::from_int(10),
                             .y = Fixed::from_int(27),
                             .frame = 0,
                             .last_frame = 0x8000,
                             .frame_step = 0x8000 / 20,
                             .sprite = 0x1FB});
    const PoolSprite run =
        dust_sprite({.running = true, .x = Fixed::from_int(10), .y = Fixed::from_int(20), .rate = 0x4000});
    CHECK(run == PoolSprite{.key = SortKey{0xDFFFF},
                            .x = Fixed::from_int(10),
                            .y = Fixed::from_int(28),
                            .frame = 0,
                            .last_frame = 0x10000,
                            .frame_step = 2621,
                            .sprite = 132});
}

TEST_CASE("a hard landing puffs the hit sprite at the worm's feet", "[thrown-effects]") {
    using wh::renderer::match_view::impact_sprite;
    CHECK(impact_sprite({.x = Fixed::from_int(10), .y = Fixed::from_int(20), .second_sprite = false}) ==
          PoolSprite{.key = SortKey{0xE0000},
                     .x = Fixed::from_int(10),
                     .y = Fixed::from_int(27),
                     .frame = 0,
                     .last_frame = 0x10000,
                     .frame_step = 6553,
                     .sprite = 118});
    CHECK(impact_sprite({.second_sprite = true}).sprite == 119U);
}

TEST_CASE("a placed worm sparkles at its target", "[thrown-effects]") {
    CHECK(wh::renderer::match_view::placement_sprite({.x = Fixed::from_int(856), .y = Fixed::from_int(-4)}) ==
          PoolSprite{.key = SortKey{0x80000},
                     .x = Fixed::from_int(856),
                     .y = Fixed::from_int(-4),
                     .frame = 0,
                     .last_frame = 0x10000,
                     .frame_step = 6553,
                     .sprite = 600});
}

TEST_CASE("a rain's shot puffs where it starts", "[thrown-effects]") {
    CHECK(wh::renderer::match_view::rain_sprite({.x = Fixed::from_int(-30), .y = Fixed::from_int(-696)}) ==
          PoolSprite{.key = SortKey{0x10000},
                     .x = Fixed::from_int(-30),
                     .y = Fixed::from_int(-696),
                     .frame = 0,
                     .last_frame = 0x10000,
                     .frame_step = 6553,
                     .sprite = 600});
}

TEST_CASE("a placed target sparkles in its team's colour in front of everything", "[thrown-effects]") {
    using wh::renderer::match_view::sparkle_sprite;
    CHECK(sparkle_sprite({.x = Fixed::from_int(525), .y = Fixed::from_int(128), .colour = 2}) ==
          PoolSprite{.key = SortKey{0},
                     .x = Fixed::from_int(525),
                     .y = Fixed::from_int(128),
                     .frame = 0,
                     .last_frame = 0x10000,
                     .frame_step = 3276,
                     .sprite = 10});
}

TEST_CASE("a shot's smoke puff drifts by two draws and ages by its scale", "[thrown-effects]") {
    const wh::sim::TrailLeft trail{
        .x = Fixed::from_int(10), .y = Fixed::from_int(20), .sprite = 0x83, .scale = 4, .secondary_random = SEED};
    const PoolSprite puff = wh::renderer::match_view::trail_sprite(trail);
    wh::math::Lcg random(SEED);
    const std::int32_t down = low(random.next()) - 0x8000;
    const std::int32_t across = low(random.next()) - 0x8000;
    CHECK(puff == PoolSprite{.key = SortKey{0x80000},
                             .x = Fixed::from_int(10),
                             .y = Fixed::from_int(20),
                             .speed_x = Fixed::from_raw(across),
                             .speed_y = Fixed::from_raw(down),
                             .frame = 0,
                             .last_frame = 0x10000,
                             .frame_step = 4 * 0x147A / 100,
                             .sprite = 0x83});
}

TEST_CASE("a shot's bubble under water is size 1 to 3 by its draw", "[thrown-effects]") {
    const wh::sim::TrailLeft trail{
        .bubble = true, .x = Fixed::from_int(10), .y = Fixed::from_int(20), .secondary_random = SEED};
    const wh::renderer::match_view::BubbleStart bubble = wh::renderer::match_view::bubble_start(trail);
    wh::math::Lcg random(SEED);
    CHECK(bubble.size == static_cast<std::int32_t>((random.next() >> 16) % 3) + 1);
    CHECK(bubble.x == Fixed::from_int(10));
    CHECK(bubble.y == Fixed::from_int(20));
    CHECK(bubble.speed_x.raw() == 0);
}

TEST_CASE("a sunk object's bubble is size 1 to 4 by its sizing of the draw", "[thrown-effects]") {
    wh::math::Lcg random(SEED);
    const std::uint32_t drawn = random.next();

    struct Case {
        wh::sim::BubbleSizing sizing;
        std::uint32_t pick;
    };

    for (const Case test : {Case{wh::sim::BubbleSizing::LOW_QUARTER, drawn & 3},
                            Case{wh::sim::BubbleSizing::HIGH_QUARTER, (drawn >> 16) & 3},
                            Case{wh::sim::BubbleSizing::HIGH_THIRD, (drawn >> 16) % 3}}) {
        CAPTURE(test.sizing);
        const wh::renderer::match_view::BubbleStart bubble =
            wh::renderer::match_view::bubble_start(wh::sim::BubbleReleased{.x = Fixed::from_int(10),
                                                                           .y = Fixed::from_int(20),
                                                                           .speed_x = Fixed::from_int(-3),
                                                                           .sizing = test.sizing,
                                                                           .secondary_random = SEED});
        CHECK(bubble.size == static_cast<std::int32_t>(test.pick) + 1);
        CHECK(bubble.x == Fixed::from_int(10));
        CHECK(bubble.y == Fixed::from_int(20));
        CHECK(bubble.speed_x == Fixed::from_int(-3));
        CHECK(bubble.speed_y.raw() == 0);
    }
}

TEST_CASE("a fire's puffs drift from it at 0x10FF00 in its smoke's sprite, three draws each", "[thrown-effects]") {
    struct Case {
        wh::sim::FireSmoke kind;
        std::uint32_t sprite;
    };

    for (const Case test :
         {Case{wh::sim::FireSmoke::BURNING, 0x267}, Case{wh::sim::FireSmoke::BURNING_SOMETHING, 0x261},
          Case{wh::sim::FireSmoke::STEAM, 0x262}}) {
        CAPTURE(test.sprite);
        const std::vector<wh::renderer::match_view::PuffStart> puffs =
            wh::renderer::match_view::fire_puff_starts(wh::sim::FireSmoked{.x = Fixed::from_int(10),
                                                                           .y = Fixed::from_int(20),
                                                                           .kind = test.kind,
                                                                           .count = 2,
                                                                           .secondary_random = SEED});
        REQUIRE(puffs.size() == 2);
        wh::math::Lcg random(SEED);

        for (const wh::renderer::match_view::PuffStart& puff : puffs) {
            const std::int32_t speed_x = low(random.next()) - 0x8000;
            const std::int32_t speed_y = low(random.next()) - 0x8000;
            const std::int32_t ageing = (low(random.next()) / 200) + 524;
            CHECK(puff.key == SortKey{0x10FF00});
            CHECK(puff.x == Fixed::from_int(10));
            CHECK(puff.y == Fixed::from_int(20));
            CHECK(puff.speed_x.raw() == speed_x);
            CHECK(puff.speed_y.raw() == speed_y);
            CHECK(puff.sprite == test.sprite);
            CHECK(puff.age_step == ageing);
        }
    }
}

TEST_CASE("a dud mine's ten puffs drift as a fire's, in dark smoke at their own sort key", "[thrown-effects]") {
    const std::vector<wh::renderer::match_view::PuffStart> puffs = wh::renderer::match_view::dud_puff_starts(
        wh::sim::DudSmoked{.x = Fixed::from_int(30), .y = Fixed::from_int(40), .secondary_random = SEED});
    REQUIRE(puffs.size() == 10);
    wh::math::Lcg random(SEED);

    for (const wh::renderer::match_view::PuffStart& puff : puffs) {
        const std::int32_t speed_x = low(random.next()) - 0x8000;
        const std::int32_t speed_y = low(random.next()) - 0x8000;
        const std::int32_t ageing = (low(random.next()) / 200) + 524;
        CHECK(puff.key == SortKey{0x8FF00});
        CHECK(puff.x == Fixed::from_int(30));
        CHECK(puff.y == Fixed::from_int(40));
        CHECK(puff.speed_x.raw() == speed_x);
        CHECK(puff.speed_y.raw() == speed_y);
        CHECK(puff.sprite == 0x267U);
        CHECK(puff.age_step == ageing);
    }
}

TEST_CASE("a spark lands up to 2 pixels either way of the shot and drifts", "[thrown-effects]") {
    const wh::sim::SparkThrown spark{.x = Fixed::from_int(10), .y = Fixed::from_int(20), .secondary_random = SEED};
    const PoolSprite sprite = wh::renderer::match_view::spark_sprite(spark);
    wh::math::Lcg random(SEED);
    const std::int32_t down = low(random.next()) - 0x8000;
    const std::int32_t across = low(random.next()) - 0x8000;
    const std::int32_t place_y = low(random.next());
    const std::int32_t place_x = low(random.next());
    CHECK(sprite == PoolSprite{.key = SortKey{0xE0000},
                               .x = Fixed::from_raw(Fixed::from_int(10).raw() + (4 * place_x) - 0x20000),
                               .y = Fixed::from_raw(Fixed::from_int(20).raw() + (4 * place_y) - 0x20000),
                               .speed_x = Fixed::from_raw(across),
                               .speed_y = Fixed::from_raw(down),
                               .frame = 0,
                               .last_frame = 0x10000,
                               .frame_step = 0x51E,
                               .sprite = 0x50});
}

TEST_CASE("the Kamikaze's flame lands up to 4 pixels right of and below the worm and drifts", "[thrown-effects]") {
    const wh::sim::FlameSparked flame{.x = Fixed::from_int(10), .y = Fixed::from_int(20), .secondary_random = SEED};
    const PoolSprite sprite = wh::renderer::match_view::flame_sprite(flame);
    wh::math::Lcg random(SEED);
    const std::int32_t down = low(random.next()) - 0x8000;
    const std::int32_t across = low(random.next()) - 0x8000;
    const std::int32_t place_y = low(random.next());
    const std::int32_t place_x = low(random.next());
    CHECK(sprite == PoolSprite{.key = SortKey{0x80000},
                               .x = Fixed::from_raw(Fixed::from_int(10).raw() + (4 * place_x)),
                               .y = Fixed::from_raw(Fixed::from_int(20).raw() + (4 * place_y)),
                               .speed_x = Fixed::from_raw(across),
                               .speed_y = Fixed::from_raw(down),
                               .frame = 0,
                               .last_frame = 0x10000,
                               .frame_step = 0x51E,
                               .sprite = 0x50});
}

TEST_CASE("a close-combat strike puffs its sprite where it strikes", "[thrown-effects]") {
    CHECK(wh::renderer::match_view::strike_sprite({.x = Fixed::from_int(5), .y = Fixed::from_int(6), .sprite = 81}) ==
          PoolSprite{.key = SortKey{0x80000},
                     .x = Fixed::from_int(5),
                     .y = Fixed::from_int(6),
                     .frame = 0,
                     .last_frame = 0x10000,
                     .frame_step = 6553,
                     .sprite = 81});
}

TEST_CASE("a gun's spent case flies up and back and falls, mirrored facing right", "[thrown-effects]") {
    const wh::sim::CaseEjected left{.x = Fixed::from_int(10),
                                    .y = Fixed::from_int(20),
                                    .facing = -1,
                                    .shotgun = false,
                                    .gravity = 0x800,
                                    .secondary_random = SEED};
    const PoolSprite thrown = wh::renderer::match_view::case_sprite(left);
    wh::math::Lcg random(SEED);
    const std::int32_t up = low(random.next()) - 0x18000;
    const std::int32_t back = low(random.next()) - 0x18000;
    CHECK(thrown == PoolSprite{.key = SortKey{0x80000},
                               .x = Fixed::from_int(10),
                               .y = Fixed::from_int(20),
                               .speed_x = Fixed::from_raw(-back),
                               .speed_y = Fixed::from_raw(up),
                               .accel_y = Fixed::from_raw(0x800),
                               .frame = 0,
                               .last_frame = 0xA0000,
                               .frame_step = 6553,
                               .sprite = 115});
    wh::sim::CaseEjected right = left;
    right.facing = 1;
    right.shotgun = true;
    const PoolSprite mirrored = wh::renderer::match_view::case_sprite(right);
    CHECK(mirrored.sprite == (117U | 0x40000U));
    CHECK(mirrored.speed_x == Fixed::from_raw(back));
}

TEST_CASE("a chip flies at twice each draw's low half less 1.0, thrown five times its direction's way", "[thrown]") {
    const Fixed x = Fixed::from_int(30);
    const Fixed y = Fixed::from_int(40);
    // Straight up: half way's draw goes nowhere across, the highest a pixel
    // a step less a 65536th down, with five pixels up against it; the draws'
    // high halves count for nothing.
    CHECK(chip_start(ChipThrown{.x = x, .y = y, .direction = 0, .first_draw = 0x12348000, .second_draw = 0xFFFF}) ==
          ChipStart{.x = x, .y = y, .speed_x = Fixed::from_raw(0), .speed_y = Fixed::from_raw(0x50000 + 0xFFFE)});
    // A quarter turn round: five pixels back across, and down the draw alone.
    CHECK(chip_start(ChipThrown{.x = x, .y = y, .direction = 0x4000, .first_draw = 0, .second_draw = 0x8000}) ==
          ChipStart{.x = x, .y = y, .speed_x = Fixed::from_raw(-0x10000 - 0x50000), .speed_y = Fixed::from_raw(0)});
    // A direction is taken modulo a turn.
    CHECK(chip_start(ChipThrown{.direction = 0x14000}) == chip_start(ChipThrown{.direction = 0x4000}));
}

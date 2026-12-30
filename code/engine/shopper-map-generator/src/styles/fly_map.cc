// SPDX-License-Identifier: GPL-3.0-or-later
// Puts a Fly map together from its pillar and two halves. Seven maps in ten
// have two equal halves, as most real ones do; the others get a right half
// of their own.
#include <styles/fly_map.hh>

#include <drawing/canvas.hh>
#include <drawing/mask.hh>
#include <drawing/weighted.hh>
#include <styles/fly_half.hh>
#include <styles/fly_pillar.hh>

#include <wh/math/random_source.hh>

#include <cstdint>
#include <optional>

namespace wh::shopper_map_generator {

Mask draw_fly_map(math::RandomSource random) {
    const bool mirrored = random.chance(70);
    FlyPlan plan;
    plan.floor = MAP_HEIGHT - (random.chance(70) ? random.between(12, 24) : random.between(36, 72));
    plan.side = random.between(10, 20);
    plan.top = random.chance(85) ? random.between(4, 60) : random.between(60, 130);
    const FlyPillar kind = pick_weighted<FlyPillar>(random, {{FlyPillar::SKYSCRAPER, 4},
                                                             {FlyPillar::PLATES, 3},
                                                             {FlyPillar::MACHINE, 4},
                                                             {FlyPillar::GOBLET, 3},
                                                             {FlyPillar::ROCKET, 3},
                                                             {FlyPillar::SPIRE, 3},
                                                             {FlyPillar::TOTEM, 4},
                                                             {FlyPillar::TWINS, 3},
                                                             {FlyPillar::ROBOT, 3}});
    plan.anchor = pick_weighted<std::optional<FlyAnchor>>(random, {{FlyAnchor::BALL, 3},
                                                                   {FlyAnchor::TILE, 2},
                                                                   {FlyAnchor::DIAMOND, 2},
                                                                   {FlyAnchor::CROSS, 2},
                                                                   {FlyAnchor::CUP, 2},
                                                                   {FlyAnchor::BOWL, 3},
                                                                   {std::nullopt, 1}});
    plan.anchor_at.x = MIDDLE - random.between(330, 470);
    plan.anchor_at.y = random.between(215, 350);
    const Mask pillar = draw_fly_pillar(random, kind, {plan.top, plan.floor});

    // Both halves choose what they favour before either is drawn.
    FlyHalf left_half(random, plan, pillar);
    std::optional<FlyHalf> right_half;

    if (!mirrored) {
        right_half.emplace(random, plan, pillar);
    }

    const Mask& left = left_half.draw();
    const Mask& right = right_half ? right_half->draw() : left;
    Mask land(MAP_WIDTH, MAP_HEIGHT);

    for (std::int32_t y = 0; y < MAP_HEIGHT; ++y) {
        for (std::int32_t x = 0; x < MIDDLE; ++x) {
            land.set(x, y, left.at(x, y));
            land.set(MAP_WIDTH - 1 - x, y, right.at(x, y));
        }
    }

    return land;
}

}  // namespace wh::shopper_map_generator

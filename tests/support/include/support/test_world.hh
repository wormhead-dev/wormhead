// SPDX-License-Identifier: GPL-3.0-or-later
// Collision for the world's unit tests: TestMatch with the landscape's
// collision shape and two solid ones, an empty landscape mask to draw solid
// pixels in, and gravestones to put in the world as plain entities (a
// gravestone keeps the base entity's physics). Every solid shape has its
// hotspot at its top-left pixel and the landscape entity stays at (0, 0), so
// an entity with the one-pixel shape at (x, y) covers landscape pixel (x, y).
#pragma once

#include <world/entities.hh>

#include <wh/math/fixed.hh>

#include <support/test_match.hh>

#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <utility>

namespace wh::sim::testing {

inline constexpr std::uint32_t PIXEL_SHAPE = 2;   // one pixel
inline constexpr std::uint32_t SQUARE_SHAPE = 3;  // three pixels square

// A mask `width` by `height` pixels with nothing set, its rows padded to
// whole dwords.
[[nodiscard]] inline CollisionMask empty_mask(std::int32_t width, std::int32_t height) {
    CollisionMask mask;
    mask.width = width;
    mask.height = height;
    mask.stride = static_cast<std::size_t>((width + 31) / 32) * 4;
    mask.rows.assign(mask.stride * static_cast<std::size_t>(height), 0);
    return mask;
}

// Sets the pixels from (left, top) up to but not including (right, bottom).
inline void fill(CollisionMask& mask, std::int32_t left, std::int32_t top, std::int32_t right, std::int32_t bottom) {
    for (std::int32_t y = top; y < bottom; ++y) {
        for (std::int32_t x = left; x < right; ++x) {
            const std::size_t at = static_cast<std::size_t>(y) * mask.stride + static_cast<std::size_t>(x / 8);
            mask.rows[at] = static_cast<std::uint8_t>(mask.rows[at] | (1u << (x % 8)));
        }
    }
}

[[nodiscard]] inline CollisionShape solid_shape(std::int32_t width, std::int32_t height) {
    CollisionShape shape{.mask = empty_mask(width, height)};
    fill(shape.mask, 0, 0, shape.mask.width, shape.mask.height);
    return shape;
}

// A TestMatch whose entities can collide: the landscape's shape over an
// empty landscape 64 pixels square, the solid shapes, and the landscape
// entity something to run into.
class TestWorld : public TestMatch {
public:
    TestWorld(std::initializer_list<int> worms_per_team = {1}) : TestMatch(worms_per_team) {
        CollisionShape landscape_mask;
        landscape_mask.landscape = true;
        state.setup.shapes[LANDSCAPE_SHAPE] = landscape_mask;
        state.setup.shapes[PIXEL_SHAPE] = solid_shape(1, 1);
        state.setup.shapes[SQUARE_SHAPE] = solid_shape(3, 3);
        state.landscape.mask = empty_mask(64, 64);
        // As construct_landscape_entity leaves it: out of the settle pass.
        entity(landscape).settle_hold = 1;
        entity(landscape).targetable = 1;
    }

    // The block of an entity of the match.
    EntityBlock& entity(ObjectId id) { return entity_of(state, id)->block; }

    // Runs f(delivery) with the manager's delivery, the way the physics
    // reaches the entity slots.
    template <typename F>
    void with_delivery(const F& f) {
        call(root, [&](auto&, MatchDelivery& delivery) { f(delivery); });
    }

    void solid(std::int32_t left, std::int32_t top, std::int32_t right, std::int32_t bottom) {
        fill(state.landscape.mask, left, top, right, bottom);
    }

    // A gravestone at pixel (x, y) in world list `layer`, as the base
    // constructor builds an entity (mass 1, no friction in this match), with
    // the one-pixel shape, colliding with the lists in `collides_with`.
    ObjectId add_stone(std::int32_t x, std::int32_t y, std::uint32_t collides_with = layer_bit(Layer::LANDSCAPE),
                       Layer layer = Layer::GRAVESTONES) {
        Gravestone stone{};
        EntityBlock& block = stone.entity.block;
        block = new_entity_block(state, layer, PIXEL_SHAPE);
        block.collides_with = collides_with;
        block.targetable = 1;
        block.x = math::Fixed::from_int(x);
        block.y = math::Fixed::from_int(y);
        const ObjectId id = state.objects.add(root, std::move(stone));
        state.world.entities.append(id);
        state.world.layers[std::to_underlying(layer)].append(id);
        return id;
    }

    // Makes a worm a solid entity of the one-pixel shape at pixel (x, y).
    EntityBlock& place_worm(std::uint32_t team_number, std::uint32_t slot, std::int32_t x, std::int32_t y,
                            std::uint32_t collides_with = layer_bit(Layer::LANDSCAPE)) {
        EntityBlock& block = worm(team_number, slot).entity.block;
        block.shape = PIXEL_SHAPE;
        block.collides_with = collides_with;
        block.targetable = 1;
        block.x = math::Fixed::from_int(x);
        block.y = math::Fixed::from_int(y);
        return block;
    }
};

}  // namespace wh::sim::testing

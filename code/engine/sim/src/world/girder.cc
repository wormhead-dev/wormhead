// SPDX-License-Identifier: GPL-3.0-or-later
#include <world/girder.hh>

#include <world/entities.hh>
#include <world/terrain_undo.hh>

#include <wh/math/wrapping.hh>
#include <wh/sim/events/land_edit.hh>

#include <cstddef>
#include <cstdint>
#include <optional>

namespace wh::sim {

namespace {

// By the rules a girder must end above the water, its reach is
// measured from its middle (31), and entities of world list 13 do not
// block it (484, the mask -8193).
constexpr std::uint32_t LIST_13 = 1u << 13;

bool bit(const CollisionMask& mask, std::int64_t x, std::int64_t y) {
    if (x < 0 || y < 0 || x >= mask.width || y >= mask.height) {
        return false;
    }

    const std::size_t at = (static_cast<std::size_t>(y) * mask.stride) + static_cast<std::size_t>(x / 8);
    return ((mask.rows[at] >> (x % 8)) & 1U) != 0;
}

const CollisionMask* image_of(MatchState& match, std::int32_t handle) {
    const auto at = static_cast<std::size_t>(handle);
    if (handle >= 0 && at < match.setup.target_images.size()) {
        if (const auto& image = match.setup.target_images[at]) {
            return &*image;
        }
    }

    match.unported.note("a target image the game data did not give");
    return nullptr;
}

// Whether the entity's shape, drawn with its hotspot on its whole-pixel
// place (the place's high words), covers pixel (x, y). The
// landscape's shape is the landscape's mask.
bool covers(const MatchState& match, const EntityBlock& entity, std::int64_t x, std::int64_t y) {
    if (entity.shape >= SHAPE_COUNT) {
        return false;
    }

    const auto& found = match.setup.shapes[entity.shape];
    if (!found) {
        return false;
    }

    const CollisionShape& shape = *found;
    const std::int64_t left = static_cast<std::int16_t>(entity.x.whole());
    const std::int64_t top = static_cast<std::int16_t>(entity.y.whole());
    if (shape.landscape) {
        return bit(match.landscape.mask, x - left, y - top);
    }

    return bit(shape.mask, x - left + shape.hot_x, y - top + shape.hot_y);
}

// The game's scratch picture: the landscape and every targetable entity of
// the lists in `layers`, against the girder's solid pixels (the overlap test,
// the blit mode 5).
bool blocked(const MatchState& match, const CollisionMask& girder, std::int32_t left, std::int32_t top,
             std::uint32_t layers) {
    for (std::size_t layer = 0; layer < WORLD_LAYER_COUNT; ++layer) {
        if ((layers & (1u << layer)) == 0) {
            continue;
        }

        const SlotList& list = match.world.layers[layer];
        for (std::size_t index = 0; index < list.size(); ++index) {
            const EntityBase* const entity = entity_of(match, list[index]);
            if (entity == nullptr || entity->block.targetable == 0) {
                continue;
            }

            for (std::int32_t row = 0; row < girder.height; ++row) {
                for (std::int32_t column = 0; column < girder.width; ++column) {
                    if (bit(girder, column, row) &&
                        covers(match, entity->block, std::int64_t{left} + column, std::int64_t{top} + row)) {
                        return true;
                    }
                }
            }
        }
    }

    return false;
}

}  // namespace

bool girder_fits(MatchState& match, ObjectId worm, std::int32_t handle, std::int32_t x, std::int32_t y) {
    const CollisionMask* const girder = image_of(match, handle);
    if (girder == nullptr) {
        return false;
    }

    const Rules rules = match.settings.rules();
    const std::int32_t left = math::wrapping_sub(x, girder->width / 2);
    const std::int32_t top = math::wrapping_sub(y, girder->height / 2);
    if (left < 0 || top < 0 || math::wrapping_add(left, girder->width) > match.setup.map_width) {
        return false;
    }

    const std::int32_t bottom = math::wrapping_add(top, girder->height);
    if (bottom > match.setup.map_height) {
        return false;
    }

    if (rules.girder_above_water() && bottom > match.data.frame.water_level) {
        return false;
    }

    if (const std::int32_t reach = match.settings.girder_reach; reach != 0) {
        const EntityBlock& entity = entity_of(match, worm)->block;
        const std::int32_t from_x = rules.girder_reach_from_middle() ? x : left;
        const std::int32_t from_y = rules.girder_reach_from_middle() ? y : top;
        const std::int32_t distance =
            math::wrapping_add(math::wrapping_abs(math::wrapping_sub(from_x, entity.x.whole())),
                               math::wrapping_abs(math::wrapping_sub(from_y, entity.y.whole())));
        if (distance > reach) {
            return false;
        }
    }

    if (match.settings.girders_overlap) {
        return true;
    }

    const std::uint32_t layers = rules.girder_ignores_list_13() ? ~LIST_13 : ~0u;
    return !blocked(match, *girder, left, top, layers);
}

void land_image(MatchState& match, const CollisionMask& image, std::int32_t x, std::int32_t y) {
    // The undo saves the picture's rectangle first. WA.exe takes the size of
    // the picture's art when a second Gfx archive gave one (for a girder or an
    // arrow): only below logic version 33, where the classic archive's arrows
    // are 16 x 16, is it another size, and no live engine, the undo's only
    // reader, plays such a match.
    const std::int32_t image_left = math::wrapping_sub(x, image.width / 2);
    const std::int32_t image_top = math::wrapping_sub(y, image.height / 2);
    save_terrain_undo(match, image_left, image_top, math::wrapping_add(image_left, image.width),
                      math::wrapping_add(image_top, image.height));
    CollisionMask& mask = match.landscape.mask;
    const std::int64_t left = std::int64_t{x} - (image.width / 2);
    const std::int64_t top = std::int64_t{y} - (image.height / 2);

    for (std::int32_t row = 0; row < image.height; ++row) {
        const std::int64_t py = top + row;

        for (std::int32_t column = 0; column < image.width; ++column) {
            const std::int64_t px = left + column;
            if (!bit(image, column, row) || px < 0 || py < 0 || px >= mask.width || py >= mask.height) {
                continue;
            }

            const std::size_t at = (static_cast<std::size_t>(py) * mask.stride) + static_cast<std::size_t>(px / 8);
            mask.rows[at] = static_cast<std::uint8_t>(mask.rows[at] | (1U << (px % 8)));
        }
    }
}

bool land_girder(MatchState& match, std::int32_t handle, std::int32_t x, std::int32_t y) {
    const CollisionMask* const girder = image_of(match, handle);
    if (girder == nullptr) {
        return false;
    }

    land_image(match, *girder, x, y);
    return true;
}

void place_girder(MatchDelivery& delivery, std::int32_t handle, std::int32_t x, std::int32_t y) {
    if (land_girder(delivery.context(), handle, x, y)) {
        delivery.emit(LandImaged{.kind = LandImageKind::GIRDER, .index = handle, .x = x, .y = y});
    }
}

}  // namespace wh::sim

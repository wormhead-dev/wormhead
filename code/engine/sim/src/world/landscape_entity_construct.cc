// SPDX-License-Identifier: GPL-3.0-or-later
#include <world/landscape_entity_construct.hh>

#include <world/collision.hh>
#include <world/entities.hh>

#include <cstdint>
#include <utility>

namespace wh::sim {

ObjectId construct_landscape_entity(MatchState& match, ObjectId manager) {
    LandscapeEntity landscape{};
    landscape.keys = {.first = 0, .second = static_cast<std::uint8_t>(std::to_underlying(RegistryKind::LANDSCAPE))};
    landscape.entity.block = new_entity_block(match, Layer::LANDSCAPE, static_cast<std::uint32_t>(LANDSCAPE_SHAPE));
    landscape.block.map_width = static_cast<std::uint32_t>(match.setup.map_width);
    landscape.block.map_height = static_cast<std::uint32_t>(match.setup.map_height);
    const ObjectId id = match.objects.add(manager, std::move(landscape));
    join_world(match, id, Layer::LANDSCAPE);
    // The position; it collides with nothing yet.
    move_to(match, id, {}, {});
    EntityBlock& entity = match.objects.get<LandscapeEntity>(id).entity.block;
    entity.settle_hold = 1;
    entity.targetable = 1;
    return id;
}

}  // namespace wh::sim

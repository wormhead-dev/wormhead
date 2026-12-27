// SPDX-License-Identifier: GPL-3.0-or-later
#include <weapons/melee.hh>

#include <match/send.hh>
#include <teams/team_records.hh>
#include <turn/attack_binding.hh>
#include <turn/immediate_shots.hh>
#include <world/entities.hh>
#include <world/entity_sound.hh>
#include <worms/worm.hh>

#include <wh/math/wrapping.hh>
#include <wh/sim/events/effects_thrown.hh>
#include <wh/sim/messages/push.hh>

#include <cstddef>
#include <cstdint>
#include <utility>

namespace wh::sim {

namespace {

// Not moving, not drowned, and no force on it this tick.
bool at_rest(const EntityBlock& block) {
    return block.speed_x.raw() == 0 && block.speed_y.raw() == 0 && block.drowned == 0 && block.active_this_tick == 0 &&
           block.accelerated == 0;
}

}  // namespace

constexpr std::int32_t HIT_PRIORITY = 3;

bool strike(MatchDelivery& delivery, const Strike& strike) {
    MatchState& match = delivery.context();
    const ObjectId self = delivery.self();
    const Worm& worm = match.objects.get<Worm>(self);
    const auto team = static_cast<std::int32_t>(worm.block.team);
    const ImmediateShotScope source(match, static_cast<std::int32_t>(worm.block.team),
                                    static_cast<std::int32_t>(worm.block.slot));
    const AttackBinding binding(match, worm.block.slot);
    const std::int32_t own_alliance = alliance_of(match, static_cast<std::uint32_t>(team));
    const std::uint32_t layers = strike.layers & ~2U;
    const std::int32_t reach = (strike.reach_x + strike.reach_y) >> 16;
    bool struck = false;

    // The list is read again after each strike, as an entity struck may
    // leave it.
    for (std::size_t index = 0; index < match.world.entities.size(); ++index) {
        const ObjectId target = match.world.entities[index];
        if (target == NO_OBJECT) {
            continue;
        }

        const EntityBlock& block = entity_of(match, target)->block;
        if (((1U << (std::to_underlying(block.layer) & 31U)) & layers) == 0) {
            continue;
        }

        if (strike.at_rest_only &&
            (target == self ||
             !((match.settings.control_rules >= 2 && block.layer == Layer::SWINGING_WORMS) || at_rest(block)))) {
            continue;
        }

        const std::int32_t across = math::wrapping_abs(math::wrapping_sub(strike.x.raw(), block.x.raw()));
        if (across >= strike.reach_x) {
            continue;
        }

        const std::int32_t along = math::wrapping_abs(math::wrapping_sub(strike.y.raw(), block.y.raw()));
        if (along >= strike.reach_y) {
            continue;
        }

        if (const std::int32_t owner = owner_team(match, target); owner != 0) {
            const bool allied = alliance_of(match, static_cast<std::uint32_t>(owner)) == own_alliance;
            if ((allied ? match.settings.friendly_phasing : match.settings.enemy_phasing) >= Phasing::DAMAGE) {
                continue;
            }
        }

        Push push{.kind = strike.kind,
                  .x = strike.x,
                  .y = strike.y,
                  .dx = strike.dx,
                  .dy = strike.dy,
                  .damage = strike.damage,
                  .team = team};

        if (!strike.at_rest_only) {
            if (reach == 0) {
                // WA.exe divides by zero here.
                match.unported.note("a fading strike of reach under a pixel");
                return struck;
            }

            std::int32_t distance = ((along + across) >> 16) - 4;
            if (distance < 4) {
                distance = 0;
            }

            push.damage = math::wrapping_mul(strike.damage, reach - distance) / reach;

            if (target == self) {
                push.dx = math::wrapping_neg(strike.dx);
                push.dy = math::wrapping_neg(strike.dy);
            }
        }

        send_to(delivery, target, push);

        if (strike.hit_sound) {
            queue_sound_at(delivery, match.objects.get<Worm>(self).entity.block, *strike.hit_sound, HIT_PRIORITY);
        }

        if (strike.hit_puff != 0) {
            delivery.emit(StrikePuffed{.x = strike.x, .y = strike.y, .sprite = strike.hit_puff});
        }

        struck = true;
    }

    return struck;
}

}  // namespace wh::sim

// SPDX-License-Identifier: GPL-3.0-or-later
#include <world/explosions.hh>

#include <match/send.hh>
#include <world/entities.hh>

#include <wh/math/distance.hh>
#include <wh/math/wrapping.hh>
#include <wh/sim/messages/blast_message.hh>
#include <wh/sim/messages/explosion_hit.hh>
#include <wh/sim/messages/push.hh>

#include <algorithm>
#include <cassert>
#include <cstddef>
#include <cstdint>

namespace wh::sim {

namespace {

using math::Fixed;

// One axis of the push: the hit along the direction, a fifth of it, scaled
// by the entity's impulse scale and the explosion's percentage.
std::int32_t push_along(std::int32_t hit, Fixed direction, Fixed impulse_scale, std::int32_t push_percent) {
    const std::int32_t along = math::wrapping_mul(hit, direction.raw()) / 5;
    const auto scaled = static_cast<std::int32_t>((static_cast<std::int64_t>(along) * impulse_scale.raw()) >> 16);
    return math::wrapping_mul(scaled, push_percent) / 100;
}

}  // namespace

void explode(MatchDelivery& delivery, Fixed x, Fixed y, std::int32_t push_percent, std::int32_t strength,
             std::int32_t reports, std::int32_t team) {
    send_registered(delivery, 0, RegistryKind::MANAGER,
                    Explosion{.kind = BlastKind::PLAIN,
                              .x = x,
                              .y = y,
                              .push_percent = push_percent,
                              .strength = strength,
                              .reports = reports,
                              .team = team});
}

std::int32_t blast_push(MatchDelivery& delivery, EntityBase& entity, std::int32_t push_percent, std::int32_t strength,
                        Fixed x, Fixed y) {
    const MatchState& match = delivery.context();
    const auto speed = static_cast<std::int32_t>(match.data.frame.movement_speed);
    const auto reach = static_cast<std::int32_t>(
        static_cast<std::uint32_t>(math::wrapping_add(math::wrapping_mul(speed, strength), 2)) << 17);
    if (reach == 0) {
        return 0;
    }

    Fixed dx = entity.block.x - x;
    Fixed dy = entity.block.y - y;
    const Fixed distance = math::normalize(dx, dy, match.settings.logic_version);
    if (distance.raw() > reach) {
        return 0;
    }

    // The reach is a nonzero multiple of 2^17, so the quotient fits.
    const auto nearness = math::fixed_divide(math::wrapping_sub(reach, distance.raw()), reach);
    assert(nearness.has_value());
    const auto hit = static_cast<std::int32_t>((static_cast<std::int64_t>(nearness.value()) * strength) >> 16);
    if (hit == 0) {
        return 0;
    }

    const Fixed impulse_scale = entity.block.impulse_scale;
    const std::int32_t push_y = push_along(hit, dy, impulse_scale, push_percent);
    const std::int32_t push_x = push_along(hit, dx, impulse_scale, push_percent);
    impulse(delivery, delivery.self(), push_x, push_y, 0);
    return hit;
}

void clear_reports_for_the_rest(const Message& received, const MatchState& match) {
    constexpr std::size_t REPORTS_WORD = offsetof(Explosion, reports) / sizeof(std::int32_t);

    if (!match.settings.rules().explosion_reports_kept() && received.shared.size() > REPORTS_WORD) {
        received.shared[REPORTS_WORD] = 0;
    }
}

void receive_as_entity(EntityBase& entity, const Message& received, MatchDelivery& delivery) {
    switch (received.id) {
    case MessageId::FRAME:
        // Its sound channel is let go once it falls silent: sound only.
        return;
    case MessageId::EXPLOSION: {
        entity.block.settle_hold = std::max(entity.block.settle_hold, 0);
        const auto blast = decode<Explosion>(received);
        const std::int32_t hit = blast_push(delivery, entity, blast.push_percent, blast.strength, blast.x, blast.y);
        entity.block.impulse_total = math::wrapping_add(entity.block.impulse_total, hit);

        if (blast.reports == 0) {
            return;
        }

        const auto share = math::divide(math::wrapping_mul(hit, 100), blast.strength);
        if (!share) {
            delivery.context().unported.note("a division WA.exe faults on (an explosion's hit report)");
            return;
        }

        send_registered(delivery, 0, RegistryKind::MANAGER, ExplosionHit{.hit_percent = *share});
        return;
    }
    case MessageId::PUSH: {
        entity.block.settle_hold = std::max(entity.block.settle_hold, 0);
        const Push push = decode<Push>(received);
        impulse(delivery, delivery.self(), push.dx, push.dy, 0);
        return;
    }
    default:
        delivery.forward(received);
        return;
    }
}

}  // namespace wh::sim

// SPDX-License-Identifier: GPL-3.0-or-later
#include <match/attack_source.hh>

#include <match/realtime.hh>
#include <objects/strike_worm.hh>
#include <objects/timed_charge.hh>
#include <weapons/arrow.hh>
#include <weapons/projectile.hh>

#include <wh/sim/state/crate.hh>
#include <wh/sim/state/dragon_ball.hh>
#include <wh/sim/state/fire.hh>
#include <wh/sim/state/gas_cloud.hh>
#include <wh/sim/state/match_state.hh>
#include <wh/sim/state/mine.hh>
#include <wh/sim/state/oil_drum.hh>
#include <wh/sim/state/worm.hh>

#include <variant>

namespace wh::sim {

AttackSource attack_source_of(const MatchState& match, ObjectId sender) {
    const auto* const node = match.objects.find(sender);
    if (node == nullptr) {
        return {};
    }

    if (const auto* const worm = std::get_if<Worm>(&node->kind)) {
        return {.team = static_cast<std::int32_t>(worm->block.team),
                .worm = static_cast<std::int32_t>(worm->block.slot)};
    }

    if (const auto* const projectile = std::get_if<Projectile>(&node->kind)) {
        return {.team = projectile->block.launch.team, .worm = projectile->block.launch.worm};
    }

    if (const auto* const mine = std::get_if<Mine>(&node->kind)) {
        return {.team = mine->block.launch.team, .worm = mine->block.launch.worm};
    }

    if (const auto* const arrow = std::get_if<Arrow>(&node->kind)) {
        return {.team = arrow->block.launch.team, .worm = arrow->block.launch.worm};
    }

    if (const auto* const charge = std::get_if<TimedCharge>(&node->kind)) {
        return {.team = charge->block.launch.team, .worm = charge->block.launch.worm};
    }

    if (const auto* const ball = std::get_if<DragonBall>(&node->kind)) {
        return {.team = ball->block.launch.team, .worm = ball->block.launch.worm};
    }

    if (const auto* const strike_worm = std::get_if<StrikeWorm>(&node->kind)) {
        return {.team = strike_worm->block.team, .worm = strike_worm->block.slot};
    }

    if (const auto* const fire = std::get_if<Fire>(&node->kind)) {
        return {.team = fire->block.launch.team, .worm = 0};
    }

    if (const auto* const cloud = std::get_if<GasCloud>(&node->kind)) {
        return {.team = cloud->block.team, .worm = 0};
    }

    if (const auto* const drum = std::get_if<OilDrum>(&node->kind)) {
        return {.team = drum->block.set_off_by, .worm = 0};
    }

    if (const auto* const crate = std::get_if<Crate>(&node->kind)) {
        return {.team = crate->block.blown_up_by, .worm = 0};
    }

    return {};
}

AttackScope::AttackScope(MatchState& match, ObjectId sender) {
    if (!realtime_active(match)) {
        return;
    }

    AttackSource source = attack_source_of(match, sender);
    if (source.team < 1 || source.team > 6) {
        return;
    }

    if (source.worm == 0) {
        if (match.transient.attack_team == source.team) {
            source.worm = match.transient.attack_worm;
        }
        if (source.worm == 0) {
            source.worm = static_cast<std::int32_t>(
                match.data.teams.teams[static_cast<std::size_t>(source.team - 1)].active_worm);
        }
    }

    if (source.worm < 1 || source.worm > 8) {
        return;
    }

    match_ = &match;
    previous_team_ = match.transient.attack_team;
    previous_worm_ = match.transient.attack_worm;
    match.transient.attack_team = source.team;
    match.transient.attack_worm = source.worm;
}

AttackScope::~AttackScope() {
    if (match_ == nullptr) {
        return;
    }

    match_->transient.attack_team = previous_team_;
    match_->transient.attack_worm = previous_worm_;
}

}  // namespace wh::sim

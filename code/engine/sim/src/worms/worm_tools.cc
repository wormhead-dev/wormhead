// SPDX-License-Identifier: GPL-3.0-or-later
#include <worms/worm_tools.hh>

#include <match/send.hh>
#include <teams/team_records.hh>
#include <worms/worm.hh>

#include <wh/math/wrapping.hh>
#include <wh/sim/messages/team_message.hh>

#include <cstdint>

namespace wh::sim {

namespace {

// Message END_TURN or SURRENDER to the manager: four bytes, the worm's team.
template <typename T>
void tell_manager(const Worm& worm, MatchDelivery& delivery) {
    send_registered(delivery, 0, RegistryKind::MANAGER, T{.team = static_cast<std::int32_t>(worm.block.team)}, 4);
}

}  // namespace

void skip_go(Worm& worm, MatchDelivery& delivery) {
    MatchState& match = delivery.context();
    const std::uint8_t control = match.setup.control_rules;
    const WormState state = state_of(worm);
    if (control < 2 ||
        (control >= 5 && (state == WormState::PARACHUTE || (state == WormState::JET_PACK && control < 8)))) {
        set_state(worm, WormState::IDLE, delivery);
    }

    tell_manager<EndTurn>(worm, delivery);
    WormRecord& record = record_of(match, worm);
    record.turn_seconds = math::wrapping_add(record.turn_seconds, 7);
}

void surrender(const Worm& worm, MatchDelivery& delivery) { tell_manager<Surrender>(worm, delivery); }

void use_utility(const Worm& worm, const WeaponDef& weapon, MatchState& match) {
    // The game shifts by the parameter's low five bits only.
    const std::uint32_t bit = 1u << (static_cast<std::uint32_t>(weapon.parameter) & 31u);
    std::uint32_t& flags = team_record(match, worm.block.team).flags;
    if (match.settings.rules().utility_bit_toggles() && (flags & bit) != 0) {
        flags &= ~bit;
    } else {
        flags |= bit;
    }
}

}  // namespace wh::sim

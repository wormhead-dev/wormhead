// SPDX-License-Identifier: GPL-3.0-or-later
#include <worms/worm_actions.hh>

#include <match/send.hh>
#include <worms/worm.hh>

#include <wh/math/wrapping.hh>
#include <wh/sim/messages/health_lost.hh>
#include <wh/sim/messages/weapon_put_away.hh>

#include <algorithm>
#include <array>
#include <cassert>
#include <span>

namespace wh::sim {

namespace {}  // namespace

void spend_health(Worm& worm, std::int32_t amount, bool force, std::int32_t multiplier, MatchDelivery& delivery) {
    MatchState& match = delivery.context();
    if (match.data.random.score_spending_blocked != 0 && !force) {
        return;
    }

    WormBlock& block = worm.block;
    const std::int32_t requested = math::wrapping_mul(amount, multiplier);

    if (match.settings.fall_damage_shown_whole) {
        block.damage_taken = math::wrapping_add(block.damage_taken, requested);
    }

    if (requested <= 0) {
        return;
    }

    WormRecord& record = record_of(match, worm);
    const std::int32_t health = record.health;
    if (health <= 0) {
        return;
    }

    const std::int32_t remaining = std::max(math::wrapping_sub(health, requested), 0);
    const std::int32_t lost = math::wrapping_sub(health, remaining);

    if (!match.settings.fall_damage_shown_whole) {
        block.damage_taken = math::wrapping_add(block.damage_taken, lost);
    }

    record.pending_damage += static_cast<std::uint32_t>(lost);
    record.health = remaining;

    if (block.health_popup_active != 0) {
        block.health_popup_progress = 0;
    }

    // A worm with health loses at least 1; WA.exe checks anyway.
    assert(lost > 0);
    send_manager(delivery, HealthLost{.team = static_cast<std::int32_t>(block.team),
                                      .worm = static_cast<std::int32_t>(block.slot),
                                      .amount = lost,
                                      .counts = state_of(worm) != WormState::KAMIKAZE ? 1 : 0});
}

void weapon_put_away(Worm& worm, MatchDelivery& delivery) {
    WormBlock& block = worm.block;
    const Weapon weapon = weapon_kind(block.weapon);
    const bool clear_pending = block.repeat_count != 0;
    block.shots = 0;
    block.shot_limit = 0;
    block.weapon = 0;

    if (clear_pending) {
        block.repeat_count = 0;
    }

    send_manager(delivery, WeaponPutAway{.team = static_cast<std::int32_t>(block.team),
                                         .worm = static_cast<std::int32_t>(block.slot),
                                         .weapon = weapon});
}

void write_decimal(std::int32_t value, std::span<std::uint8_t> text) {
    // Digits from the lowest, then reversed; the most negative value keeps
    // its sign through the wrapping negation, as WA.exe's does.
    const bool negative = value < 0;
    if (negative) {
        value = math::wrapping_neg(value);
    }

    std::array<std::uint8_t, 12> digits{};
    std::size_t length = 0;

    do {
        const std::int32_t remainder = value % 10;
        value /= 10;
        digits[length++] = static_cast<std::uint8_t>(static_cast<std::uint8_t>(remainder) + '0');
    } while (value != 0);

    if (negative) {
        digits[length++] = '-';
    }

    std::ranges::reverse(std::span(digits).first(length));
    const std::size_t written = std::min(length, text.size() - 1);
    std::copy_n(digits.begin(), written, text.begin());
    text[written] = 0;
}

}  // namespace wh::sim

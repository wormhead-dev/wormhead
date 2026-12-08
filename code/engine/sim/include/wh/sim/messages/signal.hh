// SPDX-License-Identifier: GPL-3.0-or-later
// Messages that carry no words: the id is the whole message.
#pragma once

#include <wh/sim/messages/message.hh>
#include <wh/sim/messages/payload.hh>

namespace wh::sim {

template <MessageId Id>
struct Signal {
    static constexpr MessageId ID = Id;
    friend bool operator==(Signal, Signal) = default;
};

using WormDied = Signal<MessageId::WORM_DIED>;
using Celebrate = Signal<MessageId::CELEBRATE>;
using RoundOver = Signal<MessageId::ROUND_OVER>;
using TurnOver = Signal<MessageId::TURN_OVER>;
using SuddenDeath = Signal<MessageId::SUDDEN_DEATH>;
using Poison = Signal<MessageId::POISON>;
using Collapse = Signal<MessageId::COLLAPSE>;
using ShowDamage = Signal<MessageId::SHOW_DAMAGE>;
using CloseWeaponChoice = Signal<MessageId::CLOSE_WEAPON_CHOICE>;
using FocusWorms = Signal<MessageId::FOCUS_WORMS>;
using Wait = Signal<MessageId::WAIT>;
using TeamReady = Signal<MessageId::TEAM_READY>;
using Timeout = Signal<MessageId::TIMEOUT>;
using HomeRun = Signal<MessageId::HOME_RUN>;

static_assert(MessageType<Poison> && !WordLayout<Poison>);

}  // namespace wh::sim

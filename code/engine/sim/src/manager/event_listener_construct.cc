// SPDX-License-Identifier: GPL-3.0-or-later
#include <manager/event_listener_construct.hh>

#include <cassert>
#include <cstddef>
#include <utility>

namespace wh::sim {

namespace {

// The listener passes message `id` on.
void pass_on(EventListener& listener, MessageId id) {
    const auto index = static_cast<std::size_t>(std::to_underlying(id));
    assert(index < listener.passes.size());
    listener.passes[index] = 1;
}

}  // namespace

ObjectId construct_listener(MatchState& match, ObjectId owner, ListenerKind kind,
                            std::initializer_list<MessageId> passes) {
    // The constructor clears the set and registers the listener under (0,
    // kind).
    EventListener listener{.keys = {.first = 0, .second = std::to_underlying(kind)}, .passes = {}};

    for (const MessageId id : passes) {
        pass_on(listener, id);
    }

    return match.objects.add(owner, listener);
}

ObjectId construct_projectile_listener(MatchState& match, ObjectId manager) {
    const ObjectId listener =
        construct_listener(match, manager, ListenerKind::PROJECTILES,
                           {MessageId::PUSH, MessageId::EXPLOSION, MessageId::PRE_PHYSICS, MessageId::FRAME,
                            MessageId::RENDER, MessageId::PRESENTATION, MessageId::DETONATE, MessageId::STEER_LEFT,
                            MessageId::STEER_RIGHT, MessageId::PRODUCE_INPUT});
    // Message OLD_RULE_ON only by the rules.
    EventListener& passes = match.objects.get<EventListener>(listener);

    if (!match.settings.rules().projectile_listener_skips_old_rule_on()) {
        pass_on(passes, MessageId::OLD_RULE_ON);
    }

    pass_on(passes, MessageId::ROUND_OVER);
    pass_on(passes, MessageId::ANNOUNCE);
    return listener;
}

ObjectId construct_effect_listener(MatchState& match, ObjectId manager) {
    return construct_listener(match, manager, ListenerKind::EFFECTS,
                              {MessageId::PRE_PHYSICS, MessageId::FRAME, MessageId::RENDER, MessageId::PRESENTATION});
}

ObjectId construct_fire_listener(MatchState& match, ObjectId manager) {
    return construct_listener(match, manager, ListenerKind::FIRES,
                              {MessageId::EXPLOSION, MessageId::PRE_PHYSICS, MessageId::FRAME, MessageId::RENDER,
                               MessageId::PRESENTATION, MessageId::ROUND_OVER, MessageId::TURN_OVER});
}

}  // namespace wh::sim

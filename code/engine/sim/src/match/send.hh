// SPDX-License-Identifier: GPL-3.0-or-later
// Sending a message: to one object, to the object registered under two keys,
// or to the manager. The message is handled at once, as WA.exe's call does.
#pragma once

#include <match/attack_source.hh>
#include <match/handlers.hh>
#include <match/registry.hh>

#include <wh/sim/events/match_event.hh>
#include <wh/sim/messages/blast_message.hh>
#include <wh/sim/messages/payload.hh>
#include <wh/sim/messages/push.hh>

#include <cstdint>
#include <span>
#include <type_traits>

namespace wh::sim {

// A message with a payload, from the delivering object.
[[nodiscard]] inline Message message(MatchDelivery& delivery, MessageId id, std::span<const std::int32_t> payload,
                                     std::int32_t size) {
    return Message{.id = id, .sender = delivery.self(), .payload = payload, .size = size};
}

// A message whose receivers may write into the sender's buffer.
[[nodiscard]] inline Message shared_message(MatchDelivery& delivery, MessageId id, Payload& words, std::int32_t size) {
    return Message{.id = id, .sender = delivery.self(), .payload = words, .size = size, .shared = words};
}

// The object under the keys handles the
// message, if there is one.
inline bool send_registered(MatchDelivery& delivery, std::int32_t first, RegistryKind second, const Message& message) {
    const ObjectId target = find_registered(delivery.objects(), first, second);
    if (target == NO_OBJECT) {
        return false;
    }

    delivery.send(target, message);
    return true;
}

// The byte count the game gives most messages: all 258 words for a message
// that has words, 0 for one that has none. A site that gives another passes
// it.
template <typename T>
inline constexpr bool IS_ATTACK_MESSAGE =
    std::is_same_v<std::remove_cv_t<T>, Push> || std::is_same_v<std::remove_cv_t<T>, Explosion> ||
    std::is_same_v<std::remove_cv_t<T>, ExplosionWarning>;

template <MessageType T>
inline constexpr std::int32_t DEFAULT_SIZE = std::is_empty_v<T> ? 0 : PAYLOAD_SIZE;

// A message that is one of the events (events/match_event.hh) is told to the
// observer as it is sent, before the object handles it: the cause before
// what it causes. Every typed send below does it.
template <MessageType T>
void tell_if_event(MatchDelivery& delivery, const T& sent) {
    if constexpr (IS_MATCH_EVENT<T>) {
        delivery.emit(sent);
    }
}

// `sent` from the delivering object to one object, now. Its words lie in a
// buffer on this frame while the delivery runs.
template <MessageType T>
void send_to(MatchDelivery& delivery, ObjectId target, const T& sent, std::int32_t size = DEFAULT_SIZE<T>) {
    tell_if_event(delivery, sent);
    Payload words = encode(sent);
    if constexpr (IS_ATTACK_MESSAGE<T>) {
        const AttackScope scope(delivery.context(), delivery.self());
        delivery.send(target, shared_message(delivery, T::ID, words, size));
    } else {
        delivery.send(target, shared_message(delivery, T::ID, words, size));
    }
}

template <MessageType T>
void send_manager(MatchDelivery& delivery, const T& sent, std::int32_t size = DEFAULT_SIZE<T>) {
    send_to(delivery, delivery.objects().root(), sent, size);
}

template <MessageType T>
bool send_registered(MatchDelivery& delivery, std::int32_t first, RegistryKind second, const T& sent,
                     std::int32_t size = DEFAULT_SIZE<T>) {
    tell_if_event(delivery, sent);
    Payload words = encode(sent);
    if constexpr (IS_ATTACK_MESSAGE<T>) {
        const AttackScope scope(delivery.context(), delivery.self());
        return send_registered(delivery, first, second, shared_message(delivery, T::ID, words, size));
    } else {
        return send_registered(delivery, first, second, shared_message(delivery, T::ID, words, size));
    }
}

// A new message to this object's children only, past its own handler (the
// manager's TURN_OVER, SUDDEN_DEATH and HEALTH_DROP, a team's FOCUS_WORMS).
template <MessageType T>
void send_children(MatchDelivery& delivery, const T& sent, std::int32_t size = DEFAULT_SIZE<T>) {
    tell_if_event(delivery, sent);
    Payload words = encode(sent);
    if constexpr (IS_ATTACK_MESSAGE<T>) {
        const AttackScope scope(delivery.context(), delivery.self());
        delivery.forward(shared_message(delivery, T::ID, words, size));
    } else {
        delivery.forward(shared_message(delivery, T::ID, words, size));
    }
}

}  // namespace wh::sim

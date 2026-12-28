// SPDX-License-Identifier: GPL-3.0-or-later
// The composition stage: the one place a message reaches an object.
//
// WA.exe hands a message to an object by calling its handler,
// and the handler decides whether, and when, the object's children get it:
// before its own work, after it, or not at all. The stage does the same, at
// once. What a handler does takes effect as it does it, and a message it
// passes on has been handled by everything below it when forward() returns,
// so the work after forward() sees what the children did. That is the order
// WA.exe's random draws, collisions and sync stream follow.
//
// Kinds never call each other: a handler gets its own object, the message and
// a Delivery, and reaches the rest of the match through the Delivery. The
// stage is the only code that visits an object's kind.
//
// An observer, when the stage has one, hears every delivery before the object
// handles it (Observer::delivered); it is told, never asked.
#pragma once

#include <wh/sim/stage/object_id.hh>
#include <wh/sim/stage/object_tree.hh>

#include <cassert>
#include <concepts>
#include <cstddef>
#include <utility>
#include <variant>

namespace wh::sim {

template <typename Kind, typename Message, typename Context, typename Observer>
class Stage;

// What a Context notes for as long as one of its objects is handled: nothing,
// unless the Context has a scope of its own.
template <typename Context>
class HandlingScope {
public:
    HandlingScope(Context& /*context*/, ObjectId /*object*/) {}
};

// What a handler gets besides its own object and the message: which object
// it is, and the stage's services. Context is the match-wide state a handler
// may read and change (the world, the random generators).
template <typename Kind, typename Message, typename Context, typename Observer>
class Delivery {
public:
    Delivery(Stage<Kind, Message, Context, Observer>& stage, ObjectId self) : stage_(stage), self_(self) {}

    [[nodiscard]] ObjectId self() const { return self_; }

    // This object's children each handle `message` in turn, now.
    void forward(const Message& message) { stage_.deliver_to_children(self_, message); }

    // One object handles `message`, now.
    void send(ObjectId target, const Message& message) { stage_.deliver(target, message); }

    // A new object, last among this object's children.
    ObjectId spawn(Kind kind) { return stage_.objects().add(self_, std::move(kind)); }

    void remove_self() { stage_.objects().remove(self_); }

    // Runs f(object, delivery) on another object's kind, with a delivery of
    // its own: the calls WA.exe makes on an object other than through its
    // message handler (a physics response, a state change).
    template <typename F>
    void call(ObjectId target, F&& f) {
        stage_.call(target, std::forward<F>(f));
    }

    [[nodiscard]] ObjectTree<Kind>& objects() { return stage_.objects(); }

    [[nodiscard]] Context& context() { return stage_.context(); }

    // Tells the observer, if the stage has one, what the match just did.
    template <typename Event>
    void emit(const Event& event) {
        stage_.emit(event);
    }

private:
    Stage<Kind, Message, Context, Observer>& stage_;
    ObjectId self_;
};

// What every kind provides, found by argument-dependent lookup in the kind's
// namespace: a handler for the messages.
template <typename T, typename Kind, typename Message, typename Context, typename Observer>
concept ObjectKind = requires(T& object, const Message& message, Delivery<Kind, Message, Context, Observer>& delivery) {
    { receive(object, message, delivery) } -> std::same_as<void>;
};

template <typename Kind, typename Message, typename Context, typename Observer>
inline constexpr bool ALL_OBJECT_KINDS = false;

template <typename... Kinds, typename Message, typename Context, typename Observer>
inline constexpr bool ALL_OBJECT_KINDS<std::variant<Kinds...>, Message, Context, Observer> =
    (ObjectKind<Kinds, std::variant<Kinds...>, Message, Context, Observer> && ...);

template <typename Kind, typename Message, typename Context, typename Observer>
class Stage {
    static_assert(ALL_OBJECT_KINDS<Kind, Message, Context, Observer>,
                  "every kind needs receive(object, message, delivery)");

public:
    Stage(ObjectTree<Kind>& objects, Context& context, Observer* observer = nullptr)
        : objects_(objects)
        , context_(context)
        , observer_(observer) {}

    // `target` handles `message`. An object that has been removed hears
    // nothing more.
    void deliver(ObjectId target, const Message& message) {
        auto* const node = objects_.find(target);
        if (node == nullptr || node->removed) {
            return;
        }

        if (observer_ != nullptr) {
            observer_->delivered(target, message);
        }

        const HandlingScope<Context> handled(context_, target);
        Delivery<Kind, Message, Context, Observer> delivery(*this, target);
        std::visit([&](auto& object) { receive(object, message, delivery); }, node->kind);
    }

    // The observer hears `event`; nothing comes back.
    template <typename Event>
    void emit(const Event& event) {
        if (observer_ != nullptr) {
            observer_->on_event(event);
        }
    }

    // f(object, delivery) for `target`, as a handler would run; nothing for
    // an object that has been removed.
    template <typename F>
    void call(ObjectId target, const F& f) {
        auto* const node = objects_.find(target);
        if (node == nullptr || node->removed) {
            return;
        }

        const HandlingScope<Context> handled(context_, target);
        Delivery<Kind, Message, Context, Observer> delivery(*this, target);
        std::visit([&](auto& object) { f(object, delivery); }, node->kind);
    }

    // Each child of `owner` in turn. The number of children is read again
    // after every child, so one added meanwhile hears the message too, and an
    // emptied slot is passed over.
    void deliver_to_children(ObjectId owner, const Message& message) {
        for (std::size_t index = 0;; ++index) {
            const auto& node = objects_.at(owner);
            if (index >= node.children.size()) {
                return;
            }

            if (const ObjectId child = node.children[index]; child != NO_OBJECT) {
                deliver(child, message);
            }
        }
    }

    [[nodiscard]] ObjectTree<Kind>& objects() { return objects_; }

    [[nodiscard]] Context& context() { return context_; }

    // The observer, if the stage has one, for what it hears besides
    // deliveries and events.
    [[nodiscard]] Observer* observer() const { return observer_; }

private:
    ObjectTree<Kind>& objects_;
    Context& context_;
    Observer* observer_;
};

}  // namespace wh::sim

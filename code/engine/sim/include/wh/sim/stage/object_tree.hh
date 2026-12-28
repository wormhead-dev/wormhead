// SPDX-License-Identifier: GPL-3.0-or-later
// The objects of a match, as the game keeps them: a tree. Every object but the
// root has an owner and sits in its owner's children: the manager owns the teams, a team its worms, and so on.
// Messages travel down the tree (stage.hh) and the sync stream writes it out in
// the same order, so the order of the children is WA.exe's order of work.
//
// Objects are values in a deque, so a reference to one stays valid while the
// tree grows during a delivery. A removed object, with everything below it,
// is marked at once and its slot in its owner's children emptied; the nodes
// themselves leave at sweep(), between deliveries.
#pragma once

#include <wh/sim/stage/object_id.hh>
#include <wh/sim/stage/slot_list.hh>

#include <algorithm>
#include <cassert>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <optional>
#include <stdexcept>
#include <utility>
#include <variant>

namespace wh::sim {

template <typename Kind>
class ObjectTree {
public:
    struct Node {
        ObjectId id;
        ObjectId owner;
        SlotList children;
        Kind kind;
        bool removed = false;
        // The object's own random numbers, in a match that gives it some.
        std::optional<std::uint32_t> random{};
    };

    // The root, the object that owns all the others (the manager).
    ObjectId add_root(Kind kind) {
        assert(nodes_.empty());
        return add_node(NO_OBJECT, std::move(kind));
    }

    // A new object, last among `owner`'s children.
    ObjectId add(ObjectId owner, Kind kind) {
        Node& owner_node = at(owner);
        assert(!owner_node.removed);
        const ObjectId id = add_node(owner, std::move(kind));
        owner_node.children.append(id);
        return id;
    }

    // Takes `id` and everything below it out of the match.
    void remove(ObjectId id) {
        Node* const node = find(id);
        if (node == nullptr || node->removed) {
            return;
        }

        if (Node* const owner = find(node->owner)) {
            owner->children.empty_slot(id);
        }

        mark_removed(*node);
    }

    // Drops the removed nodes. Only between deliveries: a handler running
    // holds a reference to its own node.
    void sweep() {
        std::erase_if(nodes_, [](const Node& node) { return node.removed; });
    }

    template <typename Self>
    [[nodiscard]] auto* find(this Self& self, ObjectId id) {
        const auto found = std::ranges::lower_bound(self.nodes_, id, {}, &Node::id);
        return found != self.nodes_.end() && found->id == id ? &*found : nullptr;
    }

    // The object `id`, which must be in the tree: std::out_of_range if it is
    // not, as std::map::at.
    template <typename Self>
    [[nodiscard]] auto& at(this Self& self, ObjectId id) {
        auto* const node = self.find(id);
        if (node == nullptr) {
            throw std::out_of_range("wh::sim::ObjectTree: no such object");
        }

        return *node;
    }

    // Its kind as a T: std::bad_variant_access if it is another kind.
    template <typename T, typename Self>
    [[nodiscard]] auto& get(this Self& self, ObjectId id) {
        return std::get<T>(self.at(id).kind);
    }

    [[nodiscard]] ObjectId root() const { return nodes_.empty() ? NO_OBJECT : nodes_.front().id; }

    // f(id) for every object, each before its children: the stream's order.
    template <typename F>
    void visit(const F& f) const {
        if (root() != NO_OBJECT) {
            visit_from(root(), f);
        }
    }

    // Every node in creation order, removed ones included until sweep().
    template <typename Self>
    [[nodiscard]] auto begin(this Self& self) {
        return self.nodes_.begin();
    }

    template <typename Self>
    [[nodiscard]] auto end(this Self& self) {
        return self.nodes_.end();
    }

    // Objects in the tree, removed ones included until sweep().
    [[nodiscard]] std::size_t size() const { return nodes_.size(); }

private:
    ObjectId add_node(ObjectId owner, Kind kind) {
        const ObjectId id{next_id_++};
        // Built in place: moving a whole Node through a temporary makes
        // GCC 16 -O3 warn of variant members it thinks are uninitialized.
        nodes_.emplace_back(id, owner, SlotList{}, std::move(kind));
        return id;
    }

    template <typename F>
    void visit_from(ObjectId id, const F& f) const {
        f(id);
        for (const ObjectId child : at(id).children.slots()) {
            if (child != NO_OBJECT) {
                visit_from(child, f);
            }
        }
    }

    void mark_removed(Node& node) {
        node.removed = true;

        for (const ObjectId child : node.children.slots()) {
            if (Node* const child_node = find(child)) {
                mark_removed(*child_node);
            }
        }
    }

    std::deque<Node> nodes_;
    std::uint32_t next_id_ = 1;
};

}  // namespace wh::sim

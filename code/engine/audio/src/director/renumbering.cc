// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/audio/director/renumbering.hh>

#include <wh/sim/state/match_state.hh>

#include <algorithm>

namespace wh::audio {

std::vector<OrderedObject> objects_in_order(const sim::MatchState& match) {
    std::vector<OrderedObject> order;
    std::vector<sim::ObjectId> to_visit{match.objects.root()};
    while (!to_visit.empty()) {
        const sim::ObjectId id = to_visit.back();
        to_visit.pop_back();
        const auto* node = match.objects.find(id);
        if (node == nullptr || node->removed) {
            continue;
        }

        order.push_back({.id = id, .kind = node->kind.index()});
        const std::span<const sim::ObjectId> children = node->children.slots();
        for (auto child = children.rbegin(); child != children.rend(); ++child) {
            if (*child != sim::NO_OBJECT) {
                to_visit.push_back(*child);
            }
        }
    }

    return order;
}

std::optional<std::map<sim::ObjectId, sim::ObjectId>> renumbering(std::span<const OrderedObject> before,
                                                                  std::span<const OrderedObject> after) {
    if (!std::ranges::equal(before, after, {}, &OrderedObject::kind, &OrderedObject::kind)) {
        return std::nullopt;
    }

    std::map<sim::ObjectId, sim::ObjectId> ids;

    for (std::size_t index = 0; index < before.size(); ++index) {
        ids.emplace(before[index].id, after[index].id);
    }

    return ids;
}

std::optional<std::map<sim::ObjectId, sim::ObjectId>> renumbering(const sim::MatchState& before,
                                                                  const sim::MatchState& after) {
    return renumbering(objects_in_order(before), objects_in_order(after));
}

}  // namespace wh::audio

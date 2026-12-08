// SPDX-License-Identifier: GPL-3.0-or-later
#include <match/registry.hh>

#include <variant>

namespace wh::sim {

ObjectId find_registered(const ObjectTree<Kind>& objects, std::int32_t first, RegistryKind second) {
    const StreamKeys wanted{.first = static_cast<std::uint8_t>(first), .second = static_cast<std::uint8_t>(second)};
    ObjectId found = NO_OBJECT;

    for (const auto& node : objects) {
        if (node.removed) {
            continue;
        }

        const StreamKeys keys = std::visit([](const auto& object) { return object.keys; }, node.kind);
        if (keys == wanted) {
            found = node.id;
        }
    }

    return found;
}

}  // namespace wh::sim

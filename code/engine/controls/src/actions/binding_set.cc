// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/controls/actions/binding_set.hh>

#include <wh/controls/devices/devices.hh>

#include <algorithm>
#include <cstddef>
#include <utility>

namespace wh::controls {

std::span<const Trigger> BindingSet::triggers(Action action) const { return triggers_[std::to_underlying(action)]; }

void BindingSet::bind(Action action, std::vector<Trigger> triggers) {
    triggers_[std::to_underlying(action)] = std::move(triggers);
}

void BindingSet::add(Action action, const Trigger& trigger) {
    triggers_[std::to_underlying(action)].push_back(trigger);
}

bool BindingSet::binds(Context context, Control control) const {
    for (std::size_t index = 0; index < ACTION_COUNT; ++index) {
        if (context_of(static_cast<Action>(index)) == context &&
            std::ranges::any_of(triggers_[index], [control](const Trigger& trigger) {
                return Devices::slot(trigger.control) == Devices::slot(control);
            })) {
            return true;
        }
    }

    return false;
}

}  // namespace wh::controls

// SPDX-License-Identifier: GPL-3.0-or-later
#include <rounds/team_controls.hh>

#include <cstddef>
#include <utility>

namespace wh::game {

const controls::RecordedInput* TeamControls::of(std::int32_t team) const {
    if (team < 1 || static_cast<std::size_t>(team) > kept_.size()) {
        return nullptr;
    }

    return kept_.at(static_cast<std::size_t>(team - 1)).get();
}

void TeamControls::keep(std::int32_t team, controls::RecordedInput&& controls) {
    if (team < 1 || static_cast<std::size_t>(team) > kept_.size()) {
        return;
    }

    kept_.at(static_cast<std::size_t>(team - 1)) = std::make_unique<controls::RecordedInput>(std::move(controls));
}

}  // namespace wh::game

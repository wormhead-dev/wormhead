// SPDX-License-Identifier: GPL-3.0-or-later
// Message SELECT_WEAPON taken by its team: the weapon is the team's now. A player's
// choice (its announce word) closes the weapon panel it was made in, on the
// machine whose panel it is.
#pragma once

#include <wh/ids/weapon.hh>

#include <cstdint>

namespace wh::sim {

struct WeaponChosen {
    std::int32_t team = 0;
    ids::Weapon weapon = ids::Weapon::NONE;
    std::int32_t announce = 0;
    friend bool operator==(const WeaponChosen&, const WeaponChosen&) = default;
};

}  // namespace wh::sim

// SPDX-License-Identifier: GPL-3.0-or-later
#include <weapons/traits.hh>

#include <weapons/weapon_settings.hh>

#include <wh/sim/state/projectile.hh>

namespace wh::sim {

namespace {

// One shot's settings.
void read_shot(const ShotConfig& shot, WeaponTraits& traits) {
    if (shot.fuse_ms == 0) {
        traits.shows_fuse = 1;
    }

    if (shot.detonation != Detonation::NONE) {
        traits.detonates = 1;
    }

    switch (shot.flight) {
    case Flight::HOMING:
        traits.aims_at_point = 1;
        break;
    case Flight::BALLISTIC:
    case Flight::UNKNOWN_5:
        if (shot.bounce_percent == 0) {
            traits.shows_bounce = 1;
        }

        break;
    default:
        break;
    }
}

// A launch with its shot and, for some,
// a second one.
void read_launch(const ShotSet& shots, WeaponTraits& traits) {
    if (shots.fixed_power_percent == 0) {
        traits.charges_power = 1;
    }

    read_shot(shots.first_shot, traits);
    const auto fragments = static_cast<Fragments>(shots.fragments[0]);
    if (fragments == Fragments::SECOND_SHOTS || fragments == Fragments::UNKNOWN_3) {
        read_shot(shots.second_shot, traits);
    }
}

// An air strike is aimed with the cursor: at a point, or along a direction
// when its drop moves across the map.
void read_strike(const AirStrikeWeapon& strike, WeaponTraits& traits) {
    if (strike.drop == AirStrikeDrop::SHOTS) {
        read_launch(drop_shots(strike), traits);
    }

    traits.uses_cursor = 1;

    if (strike.drop_speed != 0) {
        traits.aims_with_direction = 1;
    } else {
        traits.aims_at_point = 1;
    }
}

}  // namespace

WeaponTraits weapon_traits(const WeaponDef& weapon) {
    WeaponTraits traits;

    switch (weapon.aim_style) {
    case AimStyle::AIMED:
        if (firing_mode(weapon) == FiringMode::CHARGED) {
            read_launch(weapon_settings<LaunchSettings>(weapon).shots, traits);
        }

        break;
    case AimStyle::PLACED:
        if (placed_type(weapon) != PlacedType::SINGLE) {
            traits.aims_at_target = 1;
        }

        if (placing_mode(weapon) == PlacingMode::DROPPED) {
            read_launch(weapon_settings<LaunchSettings>(weapon).shots, traits);
        }

        break;
    case AimStyle::TARGETED:
        read_strike(strike_settings(weapon), traits);
        break;
    case AimStyle::IN_PLACE:
        if (in_place_type(weapon) == InPlaceType::TELEPORT || in_place_type(weapon) == InPlaceType::GIRDER) {
            traits.uses_cursor = 1;
            traits.aims_at_point = 1;
        }

        break;
    default:
        break;
    }

    return traits;
}

bool super_weapon(Weapon weapon, bool select_worm_super) {
    switch (weapon) {
    case Weapon::EARTH_QUAKE:
    case Weapon::SUICIDE_BOMBER:
    case Weapon::POSTAL_STRIKE:
    case Weapon::MINE_STRIKE:
    case Weapon::MOLE_SQUADRON:
    case Weapon::BRIDGEKIT:
    case Weapon::SCALES:
    case Weapon::SUPER_BANANA:
    case Weapon::SALLY_ARMY:
    case Weapon::MB_BOMB:
    case Weapon::MING_VASE:
    case Weapon::SHEEP_STRIKE:
    case Weapon::CARPET_BOMB:
    case Weapon::DONKEY:
    case Weapon::NUCLEAR_BOMB:
    case Weapon::ARMAGEDDON:
    case Weapon::FREEZE:
    case Weapon::MAGIC_BULLET:
        return true;
    case Weapon::SELECT_WORM:
        return select_worm_super;
    default:
        return false;
    }
}

bool weapon_stat_group_a(Weapon weapon) {
    switch (weapon) {
    case Weapon::HOMING_PIGEON:
    case Weapon::SHEEP_LAUNCHER:
    case Weapon::SHEEP:
    case Weapon::SUPER_SHEEP:
    case Weapon::AQUA_SHEEP:
    case Weapon::MOLE_BOMB:
    case Weapon::MOLE_SQUADRON:
    case Weapon::SALLY_ARMY:
    case Weapon::MB_BOMB:
    case Weapon::SKUNK:
    case Weapon::SHEEP_STRIKE:
    case Weapon::MAD_COW:
    case Weapon::OLD_WOMAN:
    case Weapon::DONKEY:
        return true;
    default:
        return false;
    }
}

bool weapon_stat_group_b(Weapon weapon) {
    return weapon == Weapon::NAPALM_STRIKE || weapon == Weapon::FLAME_THROWER || weapon == Weapon::PETROL_BOMB ||
           weapon == Weapon::SHEEP_STRIKE;
}

}  // namespace wh::sim

// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/sim/setup/weapon_table.hh>

#include <setup/weapon_defaults.hh>
#include <weapons/traits.hh>
#include <weapons/weapon_settings.hh>

#include <wh/sim/state/projectile.hh>

#include <array>
#include <bit>
#include <cassert>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <span>

namespace wh::sim::setup {

namespace {

// The guns' reach from logic 50.
constexpr std::int32_t FIXED_GUN_RANGE = 0x7FFF;
// The turn the Double Time is withheld from.
constexpr std::uint16_t ENDLESS_TURN_SECONDS = 0x8000;
// The weapon parameters 10000 is divided by; a zero becomes 1 first.
constexpr std::array<std::size_t, 2> DIVISOR_PARAMETERS{
    offsetof(WeaponParameters, napalm_strike) + offsetof(NapalmStrikeParameters, flame_spread_divisor),
    offsetof(WeaponParameters, petrol_bomb) + offsetof(PetrolBombParameters, flame_spread_divisor)};
// The crate's sheep's first shot hits these layers.
constexpr std::uint32_t SHEEP_COPY_LAYERS = 126;
// The alliance rows the availability sweep clears (a fixed six).
constexpr std::size_t SWEPT_ALLIANCE_ROWS = 6;

// The guns' range: a fixed cap from logic 50, the map's width below.
std::int32_t gun_range(const Rules& rules, const MatchSetup& setup) {
    if (rules.weapon_cap_fixed()) {
        return FIXED_GUN_RANGE;
    }

    return setup.map_width;
}

weapon_defaults::Choices choices(const SettingsBlock& settings, const MatchSetup& setup) {
    const Rules rules{settings.logic_version};
    return {
        .mine_strike_mines_narrowed = rules.mine_strike_mines_narrowed(),
        .missile_and_mortar_own_types = rules.missile_and_mortar_own_types(),
        .sheep_launcher_flight_changed = rules.sheep_launcher_flight_changed(),
        .older_control_rules = settings.control_rules < 2,
        .gun_range = gun_range(rules, setup),
    };
}

// The game's guards: a zero divisor becomes 1, and below logic 52 the match
// shows a message (GameState::FAULT; the text is not kept).
void repair_divisors(SettingsBlock& settings, MatchState& match) {
    for (const std::size_t divisor : DIVISOR_PARAMETERS) {
        if (settings.weapon_parameters[divisor] != 0) {
            continue;
        }

        settings.weapon_parameters[divisor] = 1;

        if (!Rules{settings.logic_version}.divisor_repair_silent()) {
            match.data.random.game_state = GameState::FAULT;
        }
    }
}

// The Sheep's shots, which the crate's sheep is launched with.
void copy_sheep(MatchSetup& setup) {
    using Copy = decltype(setup.sheep_copy);
    setup.sheep_copy = std::bit_cast<Copy>(weapon_settings<LaunchSettings>(weapon_def(setup, Weapon::SHEEP)).shots);
}

// The copy's first shot hits layers 126 and does not detonate.
void retarget_sheep_copy(MatchSetup& setup) {
    using Copy = decltype(setup.sheep_copy);
    auto sheep = std::bit_cast<ShotSet>(setup.sheep_copy);
    sheep.first_shot.hits = SHEEP_COPY_LAYERS;
    sheep.first_shot.detonation = Detonation::NONE;
    setup.sheep_copy = std::bit_cast<Copy>(sheep);
}

// An alliance's ammunition of a kind, by its place in the block: the rows
// past the sixth are written where the game writes them, over the bytes
// after the six rows.
std::size_t ammo_offset(std::size_t row, Weapon weapon) {
    return offsetof(SettingsBlock, alliances) + sizeof(AllianceRow) * row + offsetof(AllianceRow, ammo) +
           sizeof(std::int16_t) * weapon_index(weapon);
}

class BlockWords {
public:
    explicit BlockWords(SettingsBlock& settings) : bytes_(std::as_writable_bytes(std::span(&settings, 1))) {}

    [[nodiscard]] std::int16_t at(std::size_t offset) const {
        std::int16_t value = 0;
        std::memcpy(&value, bytes_.subspan(offset, sizeof(value)).data(), sizeof(value));
        return value;
    }

    void set(std::size_t offset, std::int16_t value) {
        std::memcpy(bytes_.subspan(offset, sizeof(value)).data(), &value, sizeof(value));
    }

private:
    std::span<std::byte> bytes_;
};

// With SettingsBlock::withholds_super_sheep the Super Sheep's ammunition goes
// to the Aqua Sheep, assigned below logic 10 and added (a 16-bit sum) from 10;
// without it the Aqua Sheep's is cleared.
void move_super_sheep_ammo(SettingsBlock& settings) {
    BlockWords words(settings);
    const std::size_t rows = settings.alliance_count;
    for (std::size_t row = 0; row < rows; ++row) {
        const std::size_t super_sheep = ammo_offset(row, Weapon::SUPER_SHEEP);
        const std::size_t aqua_sheep = ammo_offset(row, Weapon::AQUA_SHEEP);

        if (settings.withholds_super_sheep == 0) {
            words.set(aqua_sheep, 0);
            continue;
        }

        if (!Rules{settings.logic_version}.aqua_sheep_ammo_added()) {
            words.set(aqua_sheep, words.at(super_sheep));
        } else {
            words.set(aqua_sheep, static_cast<std::int16_t>(words.at(aqua_sheep) + words.at(super_sheep)));
        }

        words.set(super_sheep, 0);
    }
}

// The rows the move writes all lie in the block for up to ten alliances.
bool alliance_rows_fit(const SettingsBlock& settings) {
    const std::size_t rows = settings.alliance_count;
    return rows == 0 || ammo_offset(rows - 1, Weapon::AQUA_SHEEP) + sizeof(std::int16_t) <= sizeof(SettingsBlock);
}

// What does with each kind the match does not make available.
void withhold(SettingsBlock& settings, WeaponDef& weapon, std::size_t kind, WeaponAvailability availability) {
    weapon.drop_weight = 0;

    for (std::size_t row = 0; row < SWEPT_ALLIANCE_ROWS; ++row) {
        AllianceRow& alliance = settings.alliances[row];

        if (availability == WeaponAvailability::WITHHELD) {
            alliance.ammo[kind] = 0;
            alliance.delays[kind] = 0;
        } else if (availability == WeaponAvailability::BLOCKED_BY_BORDER) {
            std::int16_t& delay = alliance.delays[kind];
            if (!Rules{settings.logic_version}.negative_delays_kept() || delay >= 0) {
                delay = -1;
            }
        }
    }
}

bool double_time_withheld(const SettingsBlock& settings) {
    return Rules{settings.logic_version}.endless_turns_withhold_double_time() &&
           settings.turn_seconds >= ENDLESS_TURN_SECONDS;
}

// In playback, while one participant or none plays; live, without the
// network's event sink.
bool invisibility_withheld(const SettingsBlock& settings, const MatchSetup& setup) {
    if (settings.plays_recording != 0) {
        return settings.participant_count <= 1;
    }

    return !setup.network;
}

// The tests every kind takes.
WeaponAvailability general_availability(const SettingsBlock& settings, const MatchSetup& setup, std::int32_t weapon) {
    assert(weapon >= 0 && static_cast<std::size_t>(weapon) < WEAPON_COUNT);
    const Weapon kind = weapon_kind(weapon);
    if (setup.has_border && weapon_def(setup, kind).defined == 0) {
        return Rules{settings.logic_version}.weapon_availability_states() && settings.undefined_weapons_cleared != 0
                   ? WeaponAvailability::BLOCKED_BY_BORDER
                   : WeaponAvailability::WITHHELD;
    }

    if (super_weapon(kind, setup.select_worm_super != 0) && settings.super_weapons_available == 0) {
        return Rules{settings.logic_version}.weapon_availability_states() ? WeaponAvailability::SUPER_WEAPONS_OFF
                                                                          : WeaponAvailability::WITHHELD;
    }

    // 25 - (SettingsBlock::withholds_super_sheep != 0): the Super Sheep with
    // the flag, else the Aqua Sheep.
    const Weapon withheld = settings.withholds_super_sheep != 0 ? Weapon::SUPER_SHEEP : Weapon::AQUA_SHEEP;
    return setup.withholds_a_sheep != 0 && kind == withheld ? WeaponAvailability::WITHHELD
                                                            : WeaponAvailability::AVAILABLE;
}

}  // namespace

// The weapon table's build
std::expected<void, SetupStop> build_weapon_table(SettingsBlock& settings, MatchState& match) {
    if (!alliance_rows_fit(settings)) {
        return std::unexpected(
            SetupStop{.blocker = SetupBlocker::UNPORTED, .detail = "alliance rows past the settings block"});
    }

    MatchSetup& setup = match.setup;
    const Rules rules{settings.logic_version};
    weapon_defaults::fill_defaults(setup.weapons, choices(settings, setup));

    if (!rules.sheep_copied_late()) {
        copy_sheep(setup);
    }

    repair_divisors(settings, match);
    weapon_defaults::apply_parameters(setup.weapons, std::bit_cast<WeaponParameters>(settings.weapon_parameters));

    // Kinds 1..70: each one's `kept`.
    if (settings.weapons_kept != 0) {
        for (std::size_t kind = 1; kind < WEAPON_COUNT; ++kind) {
            setup.weapons[kind].kept = 1;
        }
    }

    move_super_sheep_ammo(settings);

    if (settings.shots_keep_turn != 0 && settings.round_ends_with_turn != 0) {
        weapon_def(setup, Weapon::SHOTGUN).shot_limit = 1;
        weapon_def(setup, Weapon::LONGBOW).shot_limit = 1;
    }

    if (rules.sheep_copied_late()) {
        copy_sheep(setup);
    }

    retarget_sheep_copy(setup);

    // The super weapons (the list super_weapon() keeps).
    for (std::size_t kind = 1; kind < WEAPON_COUNT; ++kind) {
        if (super_weapon(weapon_kind(kind), setup.select_worm_super != 0)) {
            setup.weapons[kind].drop_weight = 1;
        }
    }

    for (std::size_t kind = 1; kind < WEAPON_COUNT; ++kind) {
        const WeaponAvailability availability = weapon_availability(settings, match, static_cast<std::int32_t>(kind));
        if (availability != WeaponAvailability::AVAILABLE) {
            withhold(settings, setup.weapons[kind], kind, availability);
        }
    }

    return {};
}

// The weapon's availability
WeaponAvailability weapon_availability(const SettingsBlock& settings, const MatchState& match, std::int32_t weapon) {
    switch (weapon_kind(weapon)) {
    case Weapon::EARTH_QUAKE:
    case Weapon::NUCLEAR_BOMB:
    case Weapon::ARMAGEDDON:
        if (settings.shots_keep_turn != 0 && settings.world_weapons_kept == 0) {
            return WeaponAvailability::WITHHELD;
        }

        break;
    case Weapon::DONKEY:
        if (settings.indestructible_terrain != 0) {
            return WeaponAvailability::WITHHELD;
        }

        break;
    case Weapon::INVISIBILITY:
        if (invisibility_withheld(settings, match.setup)) {
            return WeaponAvailability::WITHHELD;
        }

        break;
    case Weapon::DOUBLE_TIME:
        if (double_time_withheld(settings)) {
            return WeaponAvailability::WITHHELD;
        }

        break;
    default:
        break;
    }

    return general_availability(settings, match.setup, weapon);
}

}  // namespace wh::sim::setup

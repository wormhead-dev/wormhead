// SPDX-License-Identifier: GPL-3.0-or-later
// The weapon table the setup's last pass builds (setup/weapon_table.hh). On every
// recording WA.exe made of a match setup, wh-sim builds the table from
// WA.exe's settings block as the setup's last pass is entered (S2) and must give
// WA.exe's table, settings block, copy of the Sheep and match state as the
// object tree is about to be built (S3). The rest are the branches no
// recording reaches, and the availability.
#include <weapons/traits.hh>
#include <weapons/weapon_settings.hh>

#include <wh/sim/recording/recording.hh>
#include <wh/sim/setup/weapon_table.hh>
#include <wh/sim/state/scheme.hh>
#include <wh/sim/state/weapon_parameters.hh>

#include <support/dataset_files.hh>
#include <support/datasets.hh>

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <format>
#include <memory>
#include <optional>
#include <random>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

using namespace wh::sim;
using namespace wh::sim::setup;
using wh::sim::testing::file_bytes;
using wh::sim::testing::pointer_file;
using wh::sim::testing::recordings_in;
using Bytes = std::vector<std::uint8_t>;

namespace {

// Where a weapon parameter is in the settings block's parameters, by name.
constexpr std::size_t BAZOOKA_DROP_WEIGHT =
    offsetof(WeaponParameters, bazooka) + offsetof(ParameterCommon, drop_weight);
constexpr std::size_t BAZOOKA_RETREAT =
    offsetof(WeaponParameters, bazooka) + offsetof(ParameterCommon, retreat_seconds);
constexpr std::size_t HOMING_DELAY =
    offsetof(WeaponParameters, homing_missile) + offsetof(HomingMissileParameters, homing_delay_ms);
constexpr std::size_t NAPALM_DIVISOR =
    offsetof(WeaponParameters, napalm_strike) + offsetof(NapalmStrikeParameters, flame_spread_divisor);
constexpr std::size_t PETROL_DIVISOR =
    offsetof(WeaponParameters, petrol_bomb) + offsetof(PetrolBombParameters, flame_spread_divisor);
constexpr std::size_t ROPE_FIRST = offsetof(WeaponParameters, ninja_rope) + offsetof(NinjaRopeParameters, unknown_1);
constexpr std::size_t PROD_DAMAGE = offsetof(WeaponParameters, prod) + offsetof(ProdParameters, damage);
constexpr std::size_t SHEEP_EXPLOSION = offsetof(WeaponParameters, sheep) + offsetof(SheepParameters, explosion_size);
constexpr std::size_t MORTAR_EXPLOSION =
    offsetof(WeaponParameters, mortar) + offsetof(MortarParameters, explosion_size);
constexpr std::size_t MORTAR_DROP =
    offsetof(WeaponParameters, mortar) + offsetof(MortarParameters, explosion_drop_percent);

}  // namespace

namespace {

const recording::NamedBytes* region_named(const recording::Checkpoint& checkpoint, std::string_view name) {
    const auto found = std::ranges::find(checkpoint.regions, name, &recording::NamedBytes::name);
    return found == checkpoint.regions.end() ? nullptr : &*found;
}

template <typename T>
T value_at(std::span<const std::uint8_t> bytes, std::size_t offset) {
    T value{};
    std::memcpy(&value, bytes.subspan(offset, sizeof(T)).data(), sizeof(T));
    return value;
}

template <typename T>
Bytes bytes_of_value(const T& value) {
    const auto bytes = std::bit_cast<std::array<std::uint8_t, sizeof(T)>>(value);
    return {bytes.begin(), bytes.end()};
}

// The first byte where two runs differ, or nothing.
std::optional<std::string> difference(std::string_view name, std::span<const std::uint8_t> ours,
                                      std::span<const std::uint8_t> theirs) {
    if (ours.size() != theirs.size()) {
        return std::format("{}: {} bytes, WA.exe's {}", name, ours.size(), theirs.size());
    }

    const auto [mine, wa] = std::ranges::mismatch(ours, theirs);

    if (mine == ours.end()) {
        return std::nullopt;
    }

    return std::format("{}: +{:#x} is {:#04x}, WA.exe's {:#04x}", name, mine - ours.begin(), *mine, *wa);
}

// The names (the game's pointers to its strings) and the crate chances the
// setup's last pass cuts before the table (the four crate chances) are not the
// table's to compare.
constexpr std::size_t NAME_WORDS = 8;
constexpr std::array<std::size_t, 4> CRATE_CHANCES{0xD938, 0xD939, 0xD93A, 0xD96A};

Bytes table_without_names(std::span<const std::uint8_t> table) {
    Bytes bytes(table.begin(), table.end());

    for (std::size_t kind = 0; kind < WEAPON_COUNT; ++kind) {
        std::fill_n(bytes.begin() + static_cast<std::ptrdiff_t>(kind * sizeof(WeaponDef)), NAME_WORDS, std::uint8_t{0});
    }

    return bytes;
}

Bytes block_without_crate_chances(std::span<const std::uint8_t> block) {
    Bytes bytes(block.begin(), block.end());

    for (const std::size_t offset : CRATE_CHANCES) {
        bytes[offset] = 0;
    }

    return bytes;
}

// Builds the table from S2 as the setup's last pass has it at the call: the
// setup's fields from S2, the border latch the map border has set by then
// (S3's), and compares with S3.
std::vector<std::string> differences_at_tree(const recording::Recording& match) {
    std::vector<std::string> found;
    const auto& before = match.before_finalize.value();
    const auto& tree = match.before_tree.value();
    const auto* settings2 = region_named(before, recording::regions::SETTINGS);
    const auto* fields2 = region_named(before, recording::regions::SETUP_FIELDS);
    const auto* settings3 = region_named(tree, recording::regions::SETTINGS);
    const auto* fields3 = region_named(tree, recording::regions::SETUP_FIELDS);
    const auto* table3 = region_named(tree, recording::regions::WEAPON_TABLE);
    const auto* random3 = region_named(tree, recording::regions::RANDOM_BLOCK);
    if (settings2 == nullptr || fields2 == nullptr || settings3 == nullptr || fields3 == nullptr || table3 == nullptr ||
        random3 == nullptr) {
        found.emplace_back("a region is not recorded");
        return found;
    }

    auto const settings =
        std::make_unique<SettingsBlock>(settings_block_of(std::span(settings2->bytes).first<sizeof(SettingsBlock)>()));
    auto const state = std::make_unique<MatchState>();
    read_setup_fields(state->setup, fields2->bytes);
    MatchSetup at_tree;
    read_setup_fields(at_tree, fields3->bytes);
    state->setup.has_border = at_tree.has_border;

    if (!build_weapon_table(*settings, *state)) {
        found.emplace_back("the build stopped");
        return found;
    }

    const Bytes ours = table_without_names(bytes_of_value(state->setup.weapons));
    if (auto different = difference("weapon table", ours, table_without_names(table3->bytes))) {
        found.push_back(*different);
    }

    // Nothing changes the table between S3 and S4.
    if (auto different = difference("weapon table at S4", ours, table_without_names(bytes_of_value(match.weapons)))) {
        found.push_back(*different);
    }

    const auto block = bytes_of(*settings);

    if (auto different =
            difference("settings", block_without_crate_chances(block), block_without_crate_chances(settings3->bytes))) {
        found.push_back(*different);
    }

    if (auto different = difference("sheep copy", state->setup.sheep_copy, at_tree.sheep_copy)) {
        found.push_back(*different);
    }

    const auto state3 = value_at<std::uint32_t>(random3->bytes, offsetof(RandomBlock, game_state));
    if (std::to_underlying(state->data.random.game_state) != state3) {
        found.push_back(
            std::format("game state: {}, WA.exe's {}", std::to_underlying(state->data.random.game_state), state3));
    }

    return found;
}

// Builds every recording's table in `directory`; the number checked.
std::size_t check_recordings(const std::filesystem::path& directory) {
    std::size_t checked = 0;

    for (const auto& path : recordings_in(directory)) {
        INFO(path.filename().string());
        const Bytes bytes = file_bytes(path);
        if (pointer_file(bytes)) {
            continue;
        }

        const auto match = recording::decode(bytes);
        REQUIRE(match.has_value());
        REQUIRE(match.value().before_finalize.has_value());
        REQUIRE(match.value().before_tree.has_value());
        const auto differences = differences_at_tree(match.value());
        for (const std::string& different : differences) {
            UNSCOPED_INFO(different);
        }

        CHECK(differences.empty());
        ++checked;
    }

    return checked;
}

}  // namespace

TEST_CASE("every recorded match builds WA.exe's weapon table from S2", "[dataset][setup][weapons]") {
    // Outside the CHECK: a missing dataset skips the case.
    const std::filesystem::path recordings = wh::testing::recordings();
    CHECK(check_recordings(recordings) == 27);
    const std::size_t replays = check_recordings(recordings / "setup");
    if (replays == 0) {
        SKIP("the replay recordings are pointer files, not their content");
    }

    CHECK(replays == 8);
}

namespace {

struct Built {
    std::unique_ptr<SettingsBlock> settings = std::make_unique<SettingsBlock>();
    std::unique_ptr<MatchState> match = std::make_unique<MatchState>();

    [[nodiscard]] const WeaponDef& weapon(Weapon kind) const { return weapon_def(match->setup, kind); }

    [[nodiscard]] ShotSet shots(Weapon kind) const { return weapon_settings<LaunchSettings>(weapon(kind)).shots; }

    [[nodiscard]] AirStrikeWeapon strike(Weapon kind) const { return strike_settings(weapon(kind)); }

    void build() const { REQUIRE(build_weapon_table(*settings, *match)); }
};

Built at_logic(std::int32_t logic_version) {
    Built built;
    built.settings->logic_version = logic_version;
    return built;
}

std::int16_t& ammo(SettingsBlock& settings, std::size_t row, Weapon kind) {
    return settings.alliances[row].ammo[weapon_index(kind)];
}

std::int16_t& delay(SettingsBlock& settings, std::size_t row, Weapon kind) {
    return settings.alliances[row].delays[weapon_index(kind)];
}

// A match whose every weapon is defined, so that the general rules apply.
std::unique_ptr<MatchState> defined_match() {
    auto match = std::make_unique<MatchState>();
    for (WeaponDef& weapon : match->setup.weapons) {
        weapon.defined = 1;
    }

    return match;
}

}  // namespace

TEST_CASE("the built-in defaults follow the logic version and the control rules", "[setup][weapons]") {
    auto const older = at_logic(30);
    older.build();
    CHECK(drop_mines(older.strike(Weapon::MINE_STRIKE)).target_layers == 124);
    CHECK(older.weapon(Weapon::HOMING_MISSILE).type == 7);
    CHECK(older.shots(Weapon::SHEEP_LAUNCHER).first_shot.flight == Flight::BALLISTIC);
    CHECK(older.shots(Weapon::GRENADE).first_shot.extra_layers == 0x42185E);
    auto const newer = at_logic(496);
    newer.settings->control_rules = 2;
    newer.build();
    CHECK(drop_mines(newer.strike(Weapon::MINE_STRIKE)).target_layers == 60);
    CHECK(newer.weapon(Weapon::HOMING_MISSILE).type == 12);
    CHECK(newer.shots(Weapon::SHEEP_LAUNCHER).first_shot.flight == Flight::UNKNOWN_5);
    CHECK(newer.shots(Weapon::GRENADE).first_shot.extra_layers == 0x42187E);
    CHECK(newer.shots(Weapon::BAZOOKA).first_shot.extra_layers == 0x400000);
}

TEST_CASE("the guns' cap is 0x7FFF from logic 50 and the map's width below", "[setup][weapons]") {
    auto const below = at_logic(49);
    below.match->setup.map_width = 1920;
    below.build();
    CHECK(weapon_settings<GunSettings>(below.weapon(Weapon::SHOTGUN)).range == 1920);
    auto const from = at_logic(50);
    from.match->setup.map_width = 1920;
    from.build();
    CHECK(weapon_settings<GunSettings>(from.weapon(Weapon::SHOTGUN)).range == 0x7FFF);
}

TEST_CASE("the weapon parameters are copied by width, scaled and divided", "[setup][weapons]") {
    auto const built = at_logic(500);
    auto& parameters = built.settings->weapon_parameters;
    parameters[BAZOOKA_DROP_WEIGHT] = 200;  // a byte
    parameters[BAZOOKA_RETREAT] = 0xFE;     // a signed byte times 1000
    parameters[HOMING_DELAY] = 0x34;        // a word
    parameters[HOMING_DELAY + 1] = 0x12;
    parameters[NAPALM_DIVISOR] = 3;         // the drops' spread is 10000 / it
    parameters[ROPE_FIRST] = 0xAB;          // the Ninja Rope's options' low byte alone
    built.build();
    CHECK(built.weapon(Weapon::BAZOOKA).drop_weight == 200);
    CHECK(built.weapon(Weapon::BAZOOKA).retreat_time == -2000);
    CHECK(built.shots(Weapon::HOMING_MISSILE).first_shot.bounce_explosion_size == 0x1234);
    CHECK(drop_shots(built.strike(Weapon::NAPALM_STRIKE)).fragments[3] == 3333);
    CHECK((built.weapon(Weapon::NINJA_ROPE).options & 0xFF) == 0xAB);
}

TEST_CASE("the Prod ends the turn's shooting only while its parameter is set", "[setup][weapons]") {
    auto const cleared = at_logic(500);
    cleared.build();
    CHECK(cleared.weapon(Weapon::PROD).ends_turn == 0);
    auto const kept = at_logic(500);
    kept.settings->weapon_parameters[PROD_DAMAGE] = 1;
    kept.build();
    CHECK(kept.weapon(Weapon::PROD).ends_turn == 1);
}

TEST_CASE("a zero divisor becomes 1, and below logic 52 the match shows a message", "[setup][weapons]") {
    auto const older = at_logic(51);
    older.settings->weapon_parameters[PETROL_DIVISOR] = 4;
    older.build();
    CHECK(older.settings->weapon_parameters[NAPALM_DIVISOR] == 1);
    CHECK(older.settings->weapon_parameters[PETROL_DIVISOR] == 4);
    CHECK(older.match->data.random.game_state == GameState::FAULT);
    CHECK(older.shots(Weapon::PETROL_BOMB).fragments[3] == 2500);
    auto const newer = at_logic(52);
    newer.build();
    CHECK(newer.settings->weapon_parameters[NAPALM_DIVISOR] == 1);
    CHECK(newer.settings->weapon_parameters[PETROL_DIVISOR] == 1);
    CHECK(newer.match->data.random.game_state == GameState::PLAYING);
    auto const repaired = at_logic(0);
    repaired.settings->weapon_parameters[NAPALM_DIVISOR] = 2;
    repaired.settings->weapon_parameters[PETROL_DIVISOR] = 2;
    repaired.build();
    CHECK(repaired.match->data.random.game_state == GameState::PLAYING);
}

TEST_CASE("the scheme can keep every weapon but the first for the next turn", "[setup][weapons]") {
    auto const plain = at_logic(500);
    plain.build();
    CHECK(plain.weapon(Weapon::BAZOOKA).kept == 0);
    auto const kept = at_logic(500);
    kept.settings->weapons_kept = 1;
    kept.build();
    CHECK(kept.weapon(Weapon::NONE).kept == 0);
    CHECK(kept.weapon(Weapon::BAZOOKA).kept == 1);
    CHECK(kept.weapon(Weapon::CRATE_SHOWER).kept == 1);
}

TEST_CASE("the table is seeded and the categories tagged", "[setup][weapons]") {
    auto const built = at_logic(500);
    built.build();
    CHECK(built.weapon(Weapon::NONE).hotkey_group == 0);
    CHECK(built.weapon(Weapon::BAZOOKA).hotkey_group == 1);
    CHECK(built.weapon(Weapon::SHEEP).hotkey_group == 5);
    CHECK(built.weapon(Weapon::JET_PACK).hotkey_group == 0);
    CHECK(built.weapon(Weapon::NONE).drop_weight == 0);
    CHECK(built.weapon(Weapon::SURRENDER).crate_payload == 1);
    CHECK(built.weapon(Weapon::NONE).name == 0);
}

TEST_CASE("the Sheep is copied before the parameters below logic -1 and after them from -1", "[setup][weapons]") {
    // The Sheep's first shot's explosion size takes its parameter, and the
    // copy holds it too.
    const auto copy_of = [](const Built& built) { return std::bit_cast<ShotSet>(built.match->setup.sheep_copy); };
    auto early = at_logic(-2);
    early.settings->weapon_parameters[SHEEP_EXPLOSION] = 77;
    early.build();
    CHECK(copy_of(early).first_shot.explosion_size == 75);
    auto late = at_logic(-1);
    late.settings->weapon_parameters[SHEEP_EXPLOSION] = 77;
    late.build();
    CHECK(copy_of(late).first_shot.explosion_size == 77);
    // The late copy's first shot is the Sheep's as the table ends, but for the
    // two fields the copy sets: either way it hits layers 126 and does not
    // detonate.
    const auto first_shot_is_the_sheeps = [&](const Built& built) {
        ShotConfig copy = copy_of(built).first_shot;
        const ShotConfig sheep = first_shot_of(built.weapon(Weapon::SHEEP));
        copy.hits = sheep.hits;
        copy.detonation = sheep.detonation;
        return bytes_of_value(copy) == bytes_of_value(sheep);
    };
    CHECK(first_shot_is_the_sheeps(late));
    CHECK_FALSE(first_shot_is_the_sheeps(early));

    for (const Built* built : {&early, &late}) {
        CHECK(copy_of(*built).first_shot.hits == 126);
        CHECK(copy_of(*built).first_shot.detonation == Detonation::NONE);
    }
}

TEST_CASE("the Super Sheep's ammunition goes to the Aqua Sheep, or the Aqua Sheep's is cleared", "[setup][weapons]") {
    auto const cleared = at_logic(500);
    cleared.settings->alliance_count = 2;
    ammo(*cleared.settings, 1, Weapon::SUPER_SHEEP) = 3;
    ammo(*cleared.settings, 1, Weapon::AQUA_SHEEP) = 4;
    cleared.build();
    CHECK(ammo(*cleared.settings, 1, Weapon::SUPER_SHEEP) == 3);
    CHECK(ammo(*cleared.settings, 1, Weapon::AQUA_SHEEP) == 0);

    auto const added = at_logic(10);
    added.settings->alliance_count = 1;
    added.settings->withholds_super_sheep = 1;
    ammo(*added.settings, 0, Weapon::SUPER_SHEEP) = 30000;
    ammo(*added.settings, 0, Weapon::AQUA_SHEEP) = 30000;
    added.build();
    CHECK(ammo(*added.settings, 0, Weapon::SUPER_SHEEP) == 0);
    CHECK(ammo(*added.settings, 0, Weapon::AQUA_SHEEP) == static_cast<std::int16_t>(-5536));

    auto const assigned = at_logic(9);
    assigned.settings->alliance_count = 1;
    assigned.settings->withholds_super_sheep = 1;
    ammo(*assigned.settings, 0, Weapon::SUPER_SHEEP) = 2;
    ammo(*assigned.settings, 0, Weapon::AQUA_SHEEP) = 5;
    assigned.build();
    CHECK(ammo(*assigned.settings, 0, Weapon::AQUA_SHEEP) == 2);
}

TEST_CASE("a seventh alliance's sheep are moved in the bytes after the six rows", "[setup][weapons]") {
    // Row 6's ammunition of kinds 24 and 25 falls on the Mortar's explosion
    // size and drop parameters; the move runs after.
    auto const built = at_logic(500);
    built.settings->alliance_count = 7;
    built.settings->withholds_super_sheep = 1;
    built.settings->weapon_parameters[MORTAR_EXPLOSION] = 5;
    built.settings->weapon_parameters[MORTAR_DROP] = 1;
    built.build();
    CHECK(built.settings->weapon_parameters[MORTAR_EXPLOSION] == 0);
    CHECK(built.settings->weapon_parameters[MORTAR_DROP] == 6);
}

TEST_CASE("more than ten alliances stop the build before it changes anything", "[setup][weapons]") {
    auto const fits = at_logic(500);
    fits.settings->alliance_count = 10;
    fits.build();
    const Built stops = at_logic(500);
    stops.settings->alliance_count = 11;
    stops.match->setup.weapons[1].kept = 7;
    const auto result = build_weapon_table(*stops.settings, *stops.match);
    REQUIRE_FALSE(result.has_value());
    CHECK(result.error().blocker == SetupBlocker::UNPORTED);
    CHECK(stops.match->setup.weapons[1].kept == 7);
}

TEST_CASE("with both turn rules the Shotgun and the Longbow set their unknown flag", "[setup][weapons]") {
    // Their own value is 2 (their built-in definition).
    for (const auto [shots, rounds] : std::array<std::array<std::uint8_t, 2>, 3>{{{1, 0}, {0, 1}, {1, 1}}}) {
        auto const built = at_logic(500);
        built.settings->shots_keep_turn = shots;
        built.settings->round_ends_with_turn = rounds;
        built.settings->world_weapons_kept = 1;
        built.build();
        const std::int32_t expected = shots != 0 && rounds != 0 ? 1 : 2;
        CHECK(built.weapon(Weapon::SHOTGUN).shot_limit == expected);
        CHECK(built.weapon(Weapon::LONGBOW).shot_limit == expected);
    }
}

TEST_CASE("the super weapons take a crate weight, and the unavailable lose it", "[setup][weapons]") {
    auto const built = at_logic(500);
    built.settings->super_weapons_available = 1;
    built.match->setup.select_worm_super = 1;
    built.build();
    CHECK(built.weapon(Weapon::SELECT_WORM).drop_weight == 1);
    CHECK(built.weapon(Weapon::MAGIC_BULLET).drop_weight == 1);
    // The Invisibility is withheld live.
    CHECK(built.weapon(Weapon::INVISIBILITY).drop_weight == 0);

    auto const off = at_logic(500);
    off.build();
    CHECK(off.weapon(Weapon::EARTH_QUAKE).drop_weight == 0);
    CHECK(off.weapon(Weapon::SELECT_WORM).drop_weight == 0);
}

TEST_CASE("a withheld weapon loses its rows, a border-blocked one its delays", "[setup][weapons]") {
    auto const withheld = at_logic(500);
    withheld.settings->indestructible_terrain = 1;
    withheld.settings->super_weapons_available = 1;

    for (std::size_t row = 0; row < 6; ++row) {
        ammo(*withheld.settings, row, Weapon::DONKEY) = 2;
        delay(*withheld.settings, row, Weapon::DONKEY) = 3;
    }

    withheld.build();

    for (std::size_t row = 0; row < 6; ++row) {
        CHECK(ammo(*withheld.settings, row, Weapon::DONKEY) == 0);
        CHECK(delay(*withheld.settings, row, Weapon::DONKEY) == 0);
    }

    // Below logic 406 every delay becomes -1; from 406 a negative one stays.
    for (const std::int32_t logic : {405, 406}) {
        auto const blocked = at_logic(logic);
        blocked.settings->undefined_weapons_cleared = 1;
        blocked.match->setup.has_border = true;
        ammo(*blocked.settings, 0, Weapon::AIR_STRIKE) = 2;
        delay(*blocked.settings, 0, Weapon::AIR_STRIKE) = 3;
        delay(*blocked.settings, 1, Weapon::AIR_STRIKE) = -5;
        blocked.build();
        REQUIRE(blocked.weapon(Weapon::AIR_STRIKE).defined == 0);
        CHECK(blocked.weapon(Weapon::AIR_STRIKE).drop_weight == 0);
        CHECK(ammo(*blocked.settings, 0, Weapon::AIR_STRIKE) == 2);
        CHECK(delay(*blocked.settings, 0, Weapon::AIR_STRIKE) == -1);
        CHECK(delay(*blocked.settings, 1, Weapon::AIR_STRIKE) == (logic < 406 ? -1 : -5));
    }

    // A super weapon the scheme leaves out keeps its rows.
    auto const off = at_logic(500);
    ammo(*off.settings, 0, Weapon::EARTH_QUAKE) = 2;
    off.build();
    CHECK(off.weapon(Weapon::EARTH_QUAKE).drop_weight == 0);
    CHECK(ammo(*off.settings, 0, Weapon::EARTH_QUAKE) == 2);
}

TEST_CASE("the world-ending weapons go while shots keep the turn, unless the scheme keeps them", "[setup][weapons]") {
    const auto settings = std::make_unique<SettingsBlock>();
    const auto match = defined_match();
    settings->super_weapons_available = 1;
    CHECK(weapon_availability(*settings, *match, 10) == WeaponAvailability::AVAILABLE);
    settings->shots_keep_turn = 1;
    CHECK(weapon_availability(*settings, *match, 10) == WeaponAvailability::WITHHELD);
    CHECK(weapon_availability(*settings, *match, 55) == WeaponAvailability::WITHHELD);
    CHECK(weapon_availability(*settings, *match, 56) == WeaponAvailability::WITHHELD);
    settings->world_weapons_kept = 1;
    CHECK(weapon_availability(*settings, *match, 56) == WeaponAvailability::AVAILABLE);
}

TEST_CASE("the Donkey, the Invisibility and the Double Time have rules of their own", "[setup][weapons]") {
    const auto settings = std::make_unique<SettingsBlock>();
    const auto match = defined_match();
    settings->super_weapons_available = 1;
    CHECK(weapon_availability(*settings, *match, 54) == WeaponAvailability::AVAILABLE);
    settings->indestructible_terrain = 1;
    CHECK(weapon_availability(*settings, *match, 54) == WeaponAvailability::WITHHELD);
    // Live, without the network's event sink, and with it.
    CHECK(weapon_availability(*settings, *match, 66) == WeaponAvailability::WITHHELD);
    match->setup.network = true;
    CHECK(weapon_availability(*settings, *match, 66) == WeaponAvailability::AVAILABLE);
    // In playback the participants decide.
    settings->plays_recording = 1;
    settings->participant_count = 1;
    CHECK(weapon_availability(*settings, *match, 66) == WeaponAvailability::WITHHELD);
    settings->participant_count = 2;
    CHECK(weapon_availability(*settings, *match, 66) == WeaponAvailability::AVAILABLE);
    // Unless the recording says how its match was played.
    match->setup.recorded_over_network = false;
    CHECK(weapon_availability(*settings, *match, 66) == WeaponAvailability::WITHHELD);
    settings->participant_count = 1;
    match->setup.recorded_over_network = true;
    CHECK(weapon_availability(*settings, *match, 66) == WeaponAvailability::AVAILABLE);
    settings->logic_version = 210;
    settings->turn_seconds = 0x8000;
    CHECK(weapon_availability(*settings, *match, 69) == WeaponAvailability::WITHHELD);
    settings->turn_seconds = 0x7FFF;
    CHECK(weapon_availability(*settings, *match, 69) == WeaponAvailability::AVAILABLE);
    settings->turn_seconds = 0x8000;
    settings->logic_version = 209;
    CHECK(weapon_availability(*settings, *match, 69) == WeaponAvailability::AVAILABLE);
}

TEST_CASE("on a bordered map an undefined weapon is cleared or removed", "[setup][weapons]") {
    const auto settings = std::make_unique<SettingsBlock>();
    const auto match = std::make_unique<MatchState>();
    CHECK(weapon_availability(*settings, *match, 1) == WeaponAvailability::AVAILABLE);
    match->setup.has_border = true;
    CHECK(weapon_availability(*settings, *match, 1) == WeaponAvailability::WITHHELD);
    settings->undefined_weapons_cleared = 1;
    CHECK(weapon_availability(*settings, *match, 1) == WeaponAvailability::WITHHELD);
    settings->logic_version = 42;
    CHECK(weapon_availability(*settings, *match, 1) == WeaponAvailability::BLOCKED_BY_BORDER);
    settings->undefined_weapons_cleared = 0;
    CHECK(weapon_availability(*settings, *match, 1) == WeaponAvailability::WITHHELD);
}

TEST_CASE("super weapons the scheme leaves out are removed, or cleared from logic 42", "[setup][weapons]") {
    const auto settings = std::make_unique<SettingsBlock>();
    const auto match = defined_match();
    settings->logic_version = 41;
    CHECK(weapon_availability(*settings, *match, 19) == WeaponAvailability::WITHHELD);
    settings->logic_version = 42;
    CHECK(weapon_availability(*settings, *match, 19) == WeaponAvailability::SUPER_WEAPONS_OFF);
    CHECK(weapon_availability(*settings, *match, 59) == WeaponAvailability::AVAILABLE);
    match->setup.select_worm_super = 1;
    CHECK(weapon_availability(*settings, *match, 59) == WeaponAvailability::SUPER_WEAPONS_OFF);
}

TEST_CASE("the withheld sheep is the Aqua Sheep, or the Super Sheep", "[setup][weapons]") {
    const auto settings = std::make_unique<SettingsBlock>();
    const auto match = defined_match();
    CHECK(weapon_availability(*settings, *match, 25) == WeaponAvailability::AVAILABLE);
    match->setup.withholds_a_sheep = 1;
    CHECK(weapon_availability(*settings, *match, 25) == WeaponAvailability::WITHHELD);
    CHECK(weapon_availability(*settings, *match, 24) == WeaponAvailability::AVAILABLE);
    settings->withholds_super_sheep = 1;
    CHECK(weapon_availability(*settings, *match, 24) == WeaponAvailability::WITHHELD);
    CHECK(weapon_availability(*settings, *match, 25) == WeaponAvailability::AVAILABLE);
}

namespace {

// FNV-1a over the bytes of a value.
void hash_bytes(std::uint64_t& hash, std::span<const std::byte> bytes) {
    for (const std::byte byte : bytes) {
        hash = (hash ^ std::to_integer<std::uint64_t>(byte)) * 0x100000001B3ULL;
    }
}

}  // namespace

TEST_CASE("the built table stays the same over fixed random setups", "[setup][weapons]") {
    // Logic versions at and around every rule the table follows.
    constexpr std::array<std::int32_t, 24> LOGIC{-3, -2, -1, 0,  9,  10, 29, 30,  31,  32,  33,  34,
                                                 41, 42, 49, 50, 51, 52, 53, 210, 495, 496, 497, 600};
    std::mt19937 random(12345);
    std::uint64_t hash = 0xCBF29CE484222325ULL;

    for (int setup = 0; setup < 500; ++setup) {
        auto settings = std::make_unique<SettingsBlock>();
        auto match = std::make_unique<MatchState>();
        const bool sparse = random() % 4 == 0;
        for (std::byte& byte : std::as_writable_bytes(std::span(settings.get(), 1))) {
            byte = static_cast<std::byte>(sparse ? (random() % 3 == 0 ? random() : 0) : random());
        }
        settings->logic_version = LOGIC.at(random() % LOGIC.size());
        settings->alliance_count = static_cast<std::uint8_t>(random() % 7);
        match->setup.map_width = static_cast<std::int32_t>(random() % 6000);
        match->setup.has_border = random() % 2 != 0;
        match->setup.select_worm_super = static_cast<std::uint8_t>(random() % 3);
        match->setup.withholds_a_sheep = static_cast<std::uint8_t>(random() % 2);
        match->setup.network = random() % 2 != 0;
        REQUIRE(build_weapon_table(*settings, *match));
        hash_bytes(hash, std::as_bytes(std::span(match->setup.weapons)));
        hash_bytes(hash, std::as_bytes(std::span(match->setup.sheep_copy)));
        hash_bytes(hash, std::as_bytes(std::span(settings.get(), 1)));
        const auto state = std::to_underlying(match->data.random.game_state);
        hash_bytes(hash, std::as_bytes(std::span(&state, 1)));
    }

    CHECK(hash == 0x40B78A4CA8C17EABULL);
}

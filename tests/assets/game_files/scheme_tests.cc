// SPDX-License-Identifier: GPL-3.0-or-later
// wh::assets::scheme: reading every version, the defaults, round trips,
// classification, validation, the RubberWorm import, built-ins and every
// error.
#include <wh/assets/game_files/scheme.hh>
#include <wh/ids/weapon.hh>

#include <support/builtin_schemes_program.hh>
#include <support/bytes_builder.hh>
#include <support/rubberworm_cases.hh>

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <set>
#include <span>
#include <string>
#include <vector>

using wh::assets::ExtendedOption;
using wh::assets::SchemeBody;
using wh::assets::SchemeError;
using wh::assets::SchemeOption;
using wh::assets::SchemeSuperWeapon;
using wh::assets::SchemeVersion;
using wh::assets::SchemeWeapon;
using wh::assets::weapon_kind;
using wh::assets::test::Bytes;

namespace {

constexpr std::size_t EXTENDED_OFFSET = wh::assets::SCHEME_EXTENDED_OFFSET;
constexpr std::size_t SUPER_OFFSET = wh::assets::SCHEME_SUPER_WEAPONS_OFFSET;

Bytes resource(std::int32_t index) {
    const auto bytes = wh::assets::test::made_builtin_schemes().file(index);
    return {bytes.begin(), bytes.end()};
}

// The second made-up built-in: a v2 file of 297 bytes.
Bytes v2_file() { return resource(2); }

// A v3 file: the v2 file with constant wind on, so 5 extended bytes.
Bytes v3_file() {
    Bytes file = v2_file();
    file[4] = 3;
    const auto defaults = wh::assets::default_extended_options();
    file.insert(file.end(), defaults.begin(), defaults.begin() + 5);
    file.back() = 1;
    return file;
}

wh::assets::LoadedScheme read(const Bytes& file, bool import = true) {
    const auto loaded = wh::assets::read_scheme(file, {.import_rubberworm = import});
    REQUIRE(loaded.has_value());
    return *loaded;
}

void check_error(const Bytes& file, SchemeError error) {
    const auto loaded = wh::assets::read_scheme(file);
    REQUIRE_FALSE(loaded.has_value());
    CHECK(loaded.error().error == error);
}

struct CrateByte {
    std::size_t weapon;
    std::uint8_t value;
};

// The v2 file with these super weapons' crate bytes set.
Bytes with_crate(const std::vector<CrateByte>& crates) {
    Bytes file = v2_file();

    for (const CrateByte& crate : crates) {
        file[5 + SUPER_OFFSET + 4 * crate.weapon + 3] = crate.value;
    }

    return file;
}

}  // namespace

TEST_CASE("a v1 file gets zero super weapons and the default extended options", "[scheme]") {
    const Bytes file = resource(4);
    REQUIRE(file.size() == 221);
    const auto loaded = read(file);
    CHECK(loaded.file_version == SchemeVersion::V1);
    CHECK(std::ranges::equal(std::span(loaded.body.bytes).first(216), std::span(file).subspan(5)));
    CHECK(std::ranges::all_of(std::span(loaded.body.bytes).subspan(SUPER_OFFSET, 76), [](auto b) { return b == 0; }));
    CHECK(std::ranges::equal(loaded.body.extended(), wh::assets::default_extended_options()));
    CHECK_FALSE(loaded.rubberworm_imported);
    CHECK(wh::assets::write_scheme(loaded.body) == file);
}

TEST_CASE("v2 and v3 files read and write back to the same bytes", "[scheme]") {
    const Bytes v2 = v2_file();
    const auto loaded = read(v2);
    CHECK(loaded.file_version == SchemeVersion::V2);
    CHECK(wh::assets::classify_scheme(loaded.body).version == SchemeVersion::V2);
    CHECK(wh::assets::write_scheme(loaded.body) == v2);
    const Bytes v3 = v3_file();
    const auto extended = read(v3);
    CHECK(extended.file_version == SchemeVersion::V3);
    CHECK(extended.body.extended_value(ExtendedOption::CONSTANT_WIND) == 1);
    const auto classification = wh::assets::classify_scheme(extended.body);
    CHECK(classification.version == SchemeVersion::V3);
    CHECK(classification.extended_length == 5);
    CHECK(wh::assets::write_scheme(extended.body) == v3);
}

TEST_CASE("the accessors read options, weapons and extended options", "[scheme]") {
    const SchemeBody body = read(v2_file()).body;
    CHECK(body.option(SchemeOption::TURN_TIME) == wh::assets::test::MADE_TURN_TIME);
    CHECK(body.option(SchemeOption::INITIAL_WORM_ENERGY) == wh::assets::test::MADE_WORM_ENERGY);
    CHECK(body.weapon(SchemeWeapon::BAZOOKA).ammo == 1);
    CHECK(body.weapon(SchemeWeapon::BAZOOKA).power == body.bytes[0x25]);
    CHECK(body.super_weapon(SchemeSuperWeapon::SUICIDE_BOMBER).ammo != 0);
    CHECK(body.extended_value(ExtendedOption::WIND_VALUE) == 100);
    CHECK(body.extended_value(ExtendedOption::GRAVITY) == 0x3D70);
    CHECK(body.extended_value(ExtendedOption::ROPE_PUSHES_WORM) == 0xFF);
    CHECK(body.extended_value(static_cast<ExtendedOption>(0x06)) == 0);
    SchemeBody negative = body;
    negative.bytes[EXTENDED_OFFSET + 0x49] = 0xFF;
    negative.bytes[EXTENDED_OFFSET + 0x05] = 0x00;
    negative.bytes[EXTENDED_OFFSET + 0x06] = 0x80;
    CHECK(negative.extended_value(ExtendedOption::SKIP_WALKING) == -1);
    CHECK(negative.extended_value(ExtendedOption::WIND_VALUE) == -32768);
}

TEST_CASE("the validator names the first option out of range", "[scheme]") {
    CHECK_FALSE(wh::assets::first_invalid_extended_option(wh::assets::default_extended_options()).has_value());
    const auto check = [](std::size_t offset, std::uint8_t value, std::optional<ExtendedOption> expected) {
        std::array<std::uint8_t, 110> extended{};
        std::ranges::copy(wh::assets::default_extended_options(), extended.begin());
        extended[offset] = value;
        CHECK(wh::assets::first_invalid_extended_option(extended) == expected);
    };
    check(0x00, 1, ExtendedOption::DATA_VERSION);
    check(0x08, 0, std::nullopt);  // gravity 0x3D00: still in range
    check(0x12, 2, ExtendedOption::UNRESTRICT_ROPE);
    check(0x26, 2, ExtendedOption::EXPLOSIONS_PUSH_ALL_OBJECTS);
    check(0x26, 0x80, std::nullopt);
    check(0x26, 0, std::nullopt);  // a three-way option takes 0, 1 and 0x80
    check(0x26, 1, std::nullopt);
    check(0x22, 1, ExtendedOption::X_IMPACT_EFFECT);
    check(0x22, 0xFF, std::nullopt);
    check(0x49, 2, ExtendedOption::SKIP_WALKING);
    check(0x49, 0xFF, std::nullopt);
    check(0x6A, 0, ExtendedOption::SHEEP_HEAVEN_BITMASK);
    check(0x04, 0x77, std::nullopt);
    std::array<std::uint8_t, 110> no_gravity{};
    std::ranges::copy(wh::assets::default_extended_options(), no_gravity.begin());
    no_gravity[0x08] = 0;
    no_gravity[0x09] = 0;
    CHECK(wh::assets::first_invalid_extended_option(no_gravity) == ExtendedOption::GRAVITY);
}

TEST_CASE("classification ignores super weapon power, and powers can be non-standard", "[scheme]") {
    SchemeBody body = wh::assets::test::made_builtin_schemes().load(4);
    CHECK(wh::assets::classify_scheme(body).version == SchemeVersion::V1);
    body.bytes[SUPER_OFFSET + 1] = 3;
    CHECK(wh::assets::classify_scheme(body).version == SchemeVersion::V1);
    SchemeBody crate_only = wh::assets::test::made_builtin_schemes().load(4);
    crate_only.bytes[SUPER_OFFSET + (std::size_t{4} * 3) + 3] = 5;  // a super weapon's crate byte alone
    CHECK(wh::assets::classify_scheme(crate_only).version == SchemeVersion::V2);
    body.bytes[SUPER_OFFSET + 2] = 1;
    CHECK(wh::assets::classify_scheme(body).version == SchemeVersion::V2);
    CHECK(wh::assets::write_scheme(body).size() == 297);
    CHECK_FALSE(wh::assets::has_nonstandard_powers(body));
    body.bytes[0x24 + 1] = 20;
    CHECK(wh::assets::has_nonstandard_powers(body));
    Bytes file = v2_file();
    file[5 + 0x24 + 1] = 20;
    CHECK(read(file).nonstandard_powers);
}

TEST_CASE("every malformed scheme fails with its reason", "[scheme]") {
    check_error({}, SchemeError::TRUNCATED_HEADER);
    check_error(Bytes{0x53, 0x43, 0x48, 0x4D}, SchemeError::TRUNCATED_HEADER);
    Bytes magic = v2_file();
    magic[0] = 'X';
    check_error(magic, SchemeError::BAD_MAGIC);

    for (const std::uint8_t version : {std::uint8_t{0}, std::uint8_t{4}, std::uint8_t{0x81}}) {
        Bytes file = v2_file();
        file[4] = version;
        check_error(file, SchemeError::UNKNOWN_VERSION);
    }

    Bytes v1 = resource(4);
    check_error(Bytes(v1.begin(), v1.end() - 1), SchemeError::TRUNCATED_BODY);
    const Bytes v2 = v2_file();
    check_error(Bytes(v2.begin(), v2.end() - 1), SchemeError::TRUNCATED_BODY);
    Bytes v3 = v3_file();
    check_error(Bytes(v3.begin(), v3.begin() + 5), SchemeError::TRUNCATED_BODY);
    check_error(Bytes(v3.begin(), v3.begin() + 100), SchemeError::TRUNCATED_BODY);
    Bytes long_v1 = v1;
    long_v1.push_back(0);
    check_error(long_v1, SchemeError::TRAILING_BYTES);
    Bytes long_v2 = v2;
    long_v2.push_back(0);
    check_error(long_v2, SchemeError::TRAILING_BYTES);
    Bytes long_v3 = v3_file();
    long_v3.resize(5 + 402 + 1, 0);
    long_v3[5 + EXTENDED_OFFSET + 0x08] = 0x70;
    std::ranges::copy(wh::assets::default_extended_options(), long_v3.begin() + 5 + EXTENDED_OFFSET);
    check_error(long_v3, SchemeError::TRAILING_BYTES);
    Bytes invalid = v3_file();
    invalid.back() = 0;  // keeps constant wind 0; now break gravity
    invalid.resize(5 + EXTENDED_OFFSET + 0x0C);
    invalid[5 + EXTENDED_OFFSET + 0x08] = 0;
    invalid[5 + EXTENDED_OFFSET + 0x09] = 0;
    invalid[5 + EXTENDED_OFFSET + 0x0A] = 0;
    invalid[5 + EXTENDED_OFFSET + 0x0B] = 0;
    const auto failed = wh::assets::read_scheme(invalid);
    REQUIRE_FALSE(failed.has_value());
    CHECK(failed.error().error == SchemeError::INVALID_EXTENDED_OPTIONS);
    CHECK(failed.error().option == ExtendedOption::GRAVITY);
}

TEST_CASE("a v1 file of exactly 297 bytes is read as v1", "[scheme]") {
    Bytes file = resource(4);
    file.resize(297, 0x55);
    const auto loaded = read(file);
    CHECK(loaded.file_version == SchemeVersion::V1);
    CHECK(loaded.body.bytes[SUPER_OFFSET] == 0);
}

TEST_CASE("RubberWorm settings in the super weapons' crate bytes become extended options", "[scheme]") {
    CHECK_FALSE(read(v2_file()).rubberworm_imported);
    const auto knock = read(with_crate({{1, 0xFF}}));
    CHECK(knock.rubberworm_imported);
    CHECK(knock.body.extended_value(ExtendedOption::ROPE_PUSHES_WORM) == 0xFE);
    CHECK(knock.body.super_weapon(SchemeSuperWeapon::SUPER_BANANA).crate_probability == 0);
    const auto unrestricted = read(with_crate({{12, 8}}));
    CHECK(unrestricted.rubberworm_imported);
    CHECK(unrestricted.body.extended_value(ExtendedOption::UNRESTRICT_ROPE) == 1);
    const auto timer = read(with_crate({{12, 4}}));
    CHECK(timer.body.extended_value(ExtendedOption::PAUSE_TIMER_WHILE_FIRING) == 0);
    const auto friction = read(with_crate({{11, 50}}));
    CHECK(friction.body.extended_value(ExtendedOption::TERRAIN_FRICTION) == 0x8000);
    const auto viscosity = read(with_crate({{14, 153}}));
    CHECK(viscosity.body.extended_value(ExtendedOption::RUBBERWORM_AIR_VISCOSITY) == 6553);
    CHECK(viscosity.body.extended_value(ExtendedOption::RUBBERWORM_AIR_VISCOSITY_WORMS) == 1);
    const auto gravity = read(with_crate({{17, 0x05}}));
    CHECK(gravity.body.extended_value(ExtendedOption::RUBBERWORM_GRAVITY_TYPE) == 1);
    CHECK(gravity.body.extended_value(ExtendedOption::RUBBERWORM_GRAVITY_STRENGTH) == 27307);
    const auto black_hole = read(with_crate({{17, 0xC3}}));
    CHECK(black_hole.body.extended_value(ExtendedOption::RUBBERWORM_GRAVITY_TYPE) == 3);
    CHECK(black_hole.body.extended_value(ExtendedOption::RUBBERWORM_GRAVITY_STRENGTH) == 0x240000);
    const auto pulled = read(with_crate({{17, 0xA1}}));
    CHECK(pulled.body.extended_value(ExtendedOption::RUBBERWORM_GRAVITY_TYPE) == 2);
    CHECK(pulled.body.extended_value(ExtendedOption::RUBBERWORM_GRAVITY_STRENGTH) == std::int64_t{-31} * 0x2000);
    // 0x41: bit 0x40 makes the step (0x41 | 0x80) + 1 = 0xC2, -62.
    const auto negative = read(with_crate({{17, 0x41}}));
    CHECK(negative.body.extended_value(ExtendedOption::RUBBERWORM_GRAVITY_STRENGTH) == -338603);
    const auto wrapped = read(with_crate({{17, 0x7F}}));
    CHECK(wrapped.body.extended_value(ExtendedOption::RUBBERWORM_GRAVITY_STRENGTH) == 0);
    // Off: the bytes stay as they are.
    const auto untouched = read(with_crate({{1, 0xFF}}), false);
    CHECK_FALSE(untouched.rubberworm_imported);
    CHECK(untouched.body.super_weapon(SchemeSuperWeapon::SUPER_BANANA).crate_probability == 0xFF);
}

TEST_CASE("the version override applies its mode's edits", "[scheme]") {
    // Version 11 is mode 3: batty rope 1.
    const auto mode3 = read(with_crate({{10, 11}}));
    CHECK(mode3.rubberworm_imported);
    CHECK(mode3.body.extended_value(ExtendedOption::BATTY_ROPE) == 1);
    CHECK(mode3.body.extended_value(ExtendedOption::ROPE_PUSHES_WORM) == 0xFF);
    CHECK(mode3.body.super_weapon(SchemeSuperWeapon::SELECT_WORM).crate_probability == 0);
    // Version 39 is mode 12.
    const auto mode12 = read(with_crate({{10, 39}}));
    CHECK(mode12.body.extended_value(ExtendedOption::GIRDER_RADIUS_ASSIST) == 1);
    CHECK(mode12.body.extended_value(ExtendedOption::ROPE_ROLL_DROPS) == 1);
    CHECK(mode12.body.extended_value(ExtendedOption::INDIAN_ROPE_GLITCH) == 1);
    CHECK(mode12.body.extended_value(ExtendedOption::SKIP_WALKING) == 1);
    CHECK(mode12.body.extended_value(ExtendedOption::BATTY_ROPE) == 0);
    // Version 1 is mode 0: nothing, unless something else was imported.
    const auto mode0 = read(with_crate({{10, 1}}));
    CHECK_FALSE(mode0.rubberworm_imported);
    CHECK(mode0.body.super_weapon(SchemeSuperWeapon::SELECT_WORM).crate_probability == 1);
    const auto mode0_imported = read(with_crate({{10, 1}, {16, 1}}));
    CHECK(mode0_imported.rubberworm_imported);
    CHECK(mode0_imported.body.super_weapon(SchemeSuperWeapon::SELECT_WORM).crate_probability == 0);
    // Above 300: no override.
    const auto high = read(with_crate({{10, 0x2D}, {0, 1}}));
    CHECK_FALSE(high.rubberworm_imported);
}

TEST_CASE("built-in schemes load as WA.exe loads them", "[scheme]") {
    CHECK(wh::assets::builtin_schemes().size() == 17);
    CHECK(wh::assets::builtin_scheme(0).index == 2);
    CHECK(wh::assets::builtin_scheme(18).index == 2);
    CHECK(wh::assets::builtin_scheme(4).resource_id == 285);
    CHECK(wh::assets::builtin_scheme(15).export_number == 4);
    CHECK(wh::assets::test::made_builtin_schemes().file(4).size() == 221);

    for (const auto& builtin : wh::assets::builtin_schemes()) {
        const SchemeBody body = wh::assets::test::made_builtin_schemes().load(builtin.index);
        CHECK(std::ranges::equal(body.extended(), wh::assets::default_extended_options()));
        CHECK(wh::assets::classify_scheme(body).version == SchemeVersion::V1);

        if (builtin.index != 17) {
            CHECK(body.weapon(SchemeWeapon::JET_PACK).ammo == 0);
        }
    }

    const SchemeBody intermediate = wh::assets::test::made_builtin_schemes().load(2);
    CHECK(intermediate.super_weapon(SchemeSuperWeapon::SELECT_WORM).ammo == 0);
    CHECK(wh::assets::test::made_builtin_schemes().file(2)[5 + 0x24 + 4 * 39] != 0);
    const SchemeBody full = wh::assets::test::made_builtin_schemes().load(17);
    CHECK(full.weapon(SchemeWeapon::JET_PACK) == read(resource(17), false).body.weapon(SchemeWeapon::JET_PACK));
}

TEST_CASE("a scheme's name is its file name without the extension", "[scheme]") {
    CHECK(wh::assets::scheme_name_from_path("User\\Schemes\\Pro.wsc") == "Pro");
    CHECK(wh::assets::scheme_name_from_path("Mine.wsc") == "Mine");
    CHECK(wh::assets::scheme_name_from_path("ab").empty());
}

TEST_CASE("every RubberWorm crate byte, flag bit and version mode", "[scheme]") {
    // The expected options come from a model of the game's scheme load, and
    // the same crates and every version were run through WA.exe's own.
    for (const auto& rubberworm : wh::assets::test::RUBBERWORM_CASES) {
        INFO(std::string(rubberworm.name));
        std::vector<CrateByte> crates;
        crates.reserve(rubberworm.crate_count);

        for (std::size_t index = 0; index < rubberworm.crate_count; ++index) {
            crates.push_back({rubberworm.crates[index].weapon, rubberworm.crates[index].value});
        }

        const auto loaded = read(with_crate(crates));
        std::array<std::uint8_t, wh::assets::SCHEME_EXTENDED_SIZE> expected{};
        std::ranges::copy(wh::assets::default_extended_options(), expected.begin());

        for (std::size_t index = 0; index < rubberworm.change_count; ++index) {
            expected[rubberworm.changes[index].offset] = rubberworm.changes[index].value;
        }

        CHECK(std::ranges::equal(loaded.body.extended(), expected));
        CHECK(loaded.rubberworm_imported == rubberworm.imported);
    }
}

TEST_CASE("a replay's scheme block over the built-in it names, or over defaults", "[scheme]") {
    const std::vector<std::uint8_t> v1(0xD8, 7);
    const std::vector<std::uint8_t> v2(0x124, 7);
    std::vector<std::uint8_t> v3(0x130, 7);

    // A built-in: its body under the block's bytes, its extended options kept.
    const SchemeBody builtin = wh::assets::test::made_builtin_schemes().load(5);
    const SchemeBody over_builtin =
        wh::assets::scheme_from_replay(wh::assets::test::made_builtin_schemes(), std::int8_t{5}, SchemeVersion::V1, v1);
    CHECK(over_builtin.bytes[0xD7] == 7);
    CHECK(std::ranges::equal(std::span(over_builtin.bytes).subspan(0xD8), std::span(builtin.bytes).subspan(0xD8)));
    CHECK(
        wh::assets::scheme_from_replay(wh::assets::test::made_builtin_schemes(), std::int8_t{5}, SchemeVersion::V2, v2)
            .bytes[0x123] == 7);

    // None: version 1 clears the super weapons; both get the default extended options.
    const std::array<std::optional<std::int8_t>, 2> nones{std::nullopt, std::int8_t{-1}};
    for (const std::optional<std::int8_t> none : nones) {
        const SchemeBody plain =
            wh::assets::scheme_from_replay(wh::assets::test::made_builtin_schemes(), none, SchemeVersion::V1, v1);
        CHECK(plain.bytes[0xD7] == 7);
        CHECK(plain.bytes[0xD8] == 0);
        CHECK(std::ranges::equal(plain.extended(), wh::assets::default_extended_options()));
        CHECK(wh::assets::scheme_from_replay(wh::assets::test::made_builtin_schemes(), none, SchemeVersion::V2, v2)
                  .bytes[0x123] == 7);
    }

    // Version 3 always starts its extended options from the defaults.
    v3[0x125] = 9;
    const SchemeBody extended =
        wh::assets::scheme_from_replay(wh::assets::test::made_builtin_schemes(), std::int8_t{5}, SchemeVersion::V3, v3);
    CHECK(extended.bytes[0x125] == 9);
    CHECK(extended.bytes[0x130] == wh::assets::default_extended_options()[0x130 - 0x124]);
}

TEST_CASE("each of the scheme's weapons is a weapon kind, in WA.exe's kind-to-slot order", "[scheme]") {
    using wh::ids::Weapon;
    CHECK(weapon_kind(SchemeWeapon::BAZOOKA) == Weapon::BAZOOKA);
    CHECK(weapon_kind(SchemeWeapon::SKUNK) == Weapon::SKUNK);
    CHECK(weapon_kind(SchemeWeapon::HOMING_PIGEON) == Weapon::HOMING_PIGEON);
    CHECK(weapon_kind(SchemeWeapon::MOLE_BOMB) == Weapon::MOLE_BOMB);
    CHECK(weapon_kind(SchemeWeapon::DAMAGE_X2) == Weapon::DAMAGEX2);
    CHECK(weapon_kind(SchemeSuperWeapon::FREEZE) == Weapon::FREEZE);
    CHECK(weapon_kind(SchemeSuperWeapon::GIRDER_STARTER_PACK) == Weapon::BRIDGEKIT);
    CHECK(weapon_kind(SchemeSuperWeapon::INDIAN_NUCLEAR_TEST) == Weapon::NUCLEAR_BOMB);
    CHECK(weapon_kind(SchemeSuperWeapon::ARMAGEDDON) == Weapon::ARMAGEDDON);

    // No kind twice, and none of them nothing.
    std::set<Weapon> kinds;
    for (std::size_t slot = 0; slot < wh::assets::SCHEME_WEAPON_COUNT; ++slot) {
        kinds.insert(weapon_kind(static_cast<SchemeWeapon>(slot)));
    }

    for (std::size_t slot = 0; slot < wh::assets::SCHEME_SUPER_WEAPON_COUNT; ++slot) {
        kinds.insert(weapon_kind(static_cast<SchemeSuperWeapon>(slot)));
    }

    CHECK(kinds.size() == wh::assets::SCHEME_WEAPON_COUNT + wh::assets::SCHEME_SUPER_WEAPON_COUNT);
    CHECK_FALSE(kinds.contains(Weapon::NONE));
}

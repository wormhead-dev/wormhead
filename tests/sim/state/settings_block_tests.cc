// SPDX-License-Identifier: GPL-3.0-or-later
// wh::sim::SettingsBlock: WA.exe's match settings block as a typed struct,
// proven on the blocks of the recorded matches (WA.exe's own bytes) and on
// a block of distinct bytes against the offsets wh-sim read it at before
// the struct existed.
#include <wh/sim/recording/recording.hh>
#include <wh/sim/state/scheme.hh>
#include <wh/sim/state/settings_block.hh>

#include <support/datasets.hh>

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <memory>
#include <span>
#include <string>
#include <vector>

using namespace wh::sim;

namespace {

std::vector<std::uint8_t> file_bytes(const std::filesystem::path& path) {
    std::ifstream file(path, std::ios::binary);
    std::vector<std::uint8_t> bytes;
    std::transform(std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>(), std::back_inserter(bytes),
                   [](char byte) { return static_cast<std::uint8_t>(byte); });
    return bytes;
}

// The settings blocks of the recorded matches, by match.
std::vector<std::pair<std::string, std::vector<std::uint8_t>>> recorded_blocks() {
    std::vector<std::filesystem::path> files;

    for (const auto& entry : std::filesystem::directory_iterator(wh::testing::recordings())) {
        if (entry.path().extension() == ".wasim") {
            files.push_back(entry.path());
        }
    }

    std::ranges::sort(files);
    std::vector<std::pair<std::string, std::vector<std::uint8_t>>> blocks;

    for (const auto& path : files) {
        const auto match = recording::decode(file_bytes(path));
        REQUIRE(match.has_value());
        blocks.emplace_back(path.stem().string(), match.value().scheme);
    }

    return blocks;
}

template <typename T>
T at(std::span<const std::uint8_t> bytes, std::size_t offset) {
    T value{};
    std::memcpy(&value, bytes.subspan(offset, sizeof(T)).data(), sizeof(T));
    return value;
}

// The settings read at WA.exe's offsets, as wh-sim read them before the
// block had a type: an independent map of where each field sits. The
// worms' count is read as the byte WA.exe reads.
Settings settings_at_offsets(std::span<const std::uint8_t> block) {
    const auto byte = [&](std::size_t offset) { return at<std::uint8_t>(block, offset); };
    const auto signed_byte = [&](std::size_t offset) { return at<std::int8_t>(block, offset); };
    const auto flag = [&](std::size_t offset) { return byte(offset) != 0; };
    const auto word = [&](std::size_t offset) { return at<std::uint16_t>(block, offset); };
    Settings settings;
    settings.logic_version = at<std::int32_t>(block, 0xD778);
    settings.weapon_drop_flags_hidden = flag(0x44B);
    settings.emulation_bucket = signed_byte(0xD9B1);
    settings.tracked_objects =
        at<std::int32_t>(block, 0xD9B4) != 0 && static_cast<std::uint32_t>(settings.emulation_bucket - 2) >= 0x21;
    settings.timer_waits_for_worm = flag(0xD943);
    settings.no_team_draw_after_delay = flag(0xD941);
    settings.fall_damage = byte(0xD926);
    settings.fall_damage_shown_whole = flag(0xD94A);
    settings.hit_refreshes_fall_damage = flag(0xD95B);
    settings.hit_particles = byte(0xD953);
    settings.roof_without_border = flag(0xD94B);
    settings.worm_push_percent = byte(0xD952);
    settings.girder_reach = word(0xD950);
    settings.girder_cursor_kept_close = flag(0xD98C);
    settings.friendly_phasing = static_cast<Phasing>(byte(0xD95C));
    settings.enemy_phasing = static_cast<Phasing>(byte(0xD95D));
    settings.walk_pause = signed_byte(0xD971);
    settings.roof_mode = at<RoofMode>(block, 0xD972);
    settings.terrain_overlap_phasing = signed_byte(0xD974) != 0;
    settings.max_speed = at<std::int32_t>(block, 0xD978);
    settings.max_rope_speed = at<std::int32_t>(block, 0xD97C);
    settings.rope_aim_unlimited = flag(0xD96C);
    settings.early_emulation = flag(0xD9B3);
    settings.bounce = at<std::int32_t>(block, 0xD9B4);
    settings.air_drag = at<std::uint32_t>(block, 0xD9B8);
    settings.air_drag_on_worms = flag(0xD9BC);
    settings.wind_push = at<std::uint32_t>(block, 0xD9C0);
    settings.wind_push_on_worms = flag(0xD9C4);
    settings.wind_delivery = at<WindDelivery>(block, 0xD9C5);
    settings.centre_pushes = flag(0xD9C6);
    settings.field_gravity = at<std::int32_t>(block, 0xD9C8);
    settings.capture_idle_position = flag(0xD9CE);
    settings.crate_health = byte(0xD93B);
    settings.super_weapons_available = flag(0xD93C);
    settings.withholds_super_sheep = flag(0xD956);
    settings.hidden_crates = flag(0xD9A0);
    settings.dud_mines = flag(0xD929);
    settings.max_mines = at<std::uint32_t>(block, 0xD990);
    settings.max_fires = at<std::uint32_t>(block, 0xD994);
    settings.fire_turn_cooling = at<std::int32_t>(block, 0xD998);
    settings.fire_burn_cooling = byte(0xD99C);
    settings.drops_past_shot_limit = flag(0xD96D);
    settings.jet_pack_speed_limit = at<std::int32_t>(block, 0xD980);
    settings.drill_push_carries_speed = flag(0xD984);
    settings.instant_utilities = flag(0xD9AE);
    settings.replay_damage = word(0xD92A);
    settings.replay_kills = byte(0xD92C);
    settings.impact_slide_threshold = signed_byte(0xD965);
    settings.impact_on_floor = flag(0xD966);
    settings.skim_policy = at<SkimPolicy>(block, 0xD967);
    settings.bounce_probe = flag(0xD970);
    settings.periodic_weapon_drops = flag(0xD9CD);
    settings.weapon_options = byte(0xD9A5);
    settings.entity_friction = at<std::int32_t>(block, 0xD780);
    settings.friction_from_percent = flag(0xD785);
    settings.friction_percent = byte(0xD784);
    settings.projectiles_start_awake = flag(0xD973);
    settings.explosions_push_projectiles = flag(0xD99F);
    settings.girders_overlap = flag(0xD99E);
    settings.pixel_bug = flag(0xD9B0);
    settings.aim_wraps = flag(0xD95E);
    settings.aim_snap_after_shot = signed_byte(0xD95F);
    settings.charge_falls_back = flag(0xD960);
    settings.aim_limits_off = flag(0xD96F);
    settings.long_fuses = flag(0xD9D0);
    settings.anti_lock_aim = flag(0xD9D1);
    settings.team_count = byte(0x44C);
    settings.alliance_count = byte(0xD0BC);
    settings.first_alliance = signed_byte(0xD772);

    for (std::size_t alliance = 0; alliance < settings.alliance_opening_team.size(); ++alliance) {
        settings.alliance_opening_team[alliance] = signed_byte(0xD0BE + 0x11E * alliance);
    }

    for (std::size_t team = 0; team < settings.roster.size(); ++team) {
        const std::size_t record = 0x450 + 0xBB8 * team;
        RosterTeam& roster = settings.roster[team];
        roster.player = signed_byte(record);
        roster.speech_bank = byte(record + 1);
        roster.passive = byte(record + 2);
        roster.alliance = signed_byte(record + 3);
        roster.worm_count = byte(record + 0xBB4);

        for (std::size_t worm = 0; worm < roster.must_survive.size(); ++worm) {
            roster.must_survive[worm] = byte(record + 0xA76 + 40 * worm);
        }
    }

    settings.local_player = signed_byte(0xD9DC);
    settings.start_wait_seconds = word(0xD788);
    settings.lag_wait_seconds = word(0xD78A);
    settings.turn_seconds = word(0xD932);
    settings.retreat_seconds = byte(0xD92E);
    settings.min_retreat_seconds = byte(0xD92D);
    settings.retreat_on_timeout = flag(0xD9A3);
    settings.shots_keep_turn = flag(0xD946);
    settings.hurt_keeps_turn = flag(0xD944);
    settings.ready_seconds = byte(0xD94E);
    settings.worm_select = at<WormSelect>(block, 0xD925);
    settings.worm_select_until_sudden_death = flag(0xD940);
    settings.worm_select_after_moving = flag(0xD962);
    settings.worm_choice_keeps_wait = flag(0xD961);
    settings.round_ends_with_turn = flag(0xD945);
    settings.menu_without_draw = flag(0xD947);
    settings.menu_without_sudden_death = flag(0xD948);
    settings.cure_scope = at<CureScope>(block, 0xD9A4);
    settings.jet_pack_release_stands = flag(0xD96E);
    settings.super_weapons = static_cast<SuperWeapons>(byte(0xD964));
    settings.win_condition = at<WinCondition>(block, 0xD9D4);
    settings.round_time_exact = flag(0xD9AC);
    settings.sudden_death_ends_round = flag(0xD942);
    settings.water_rise_per_turn = byte(0xD93D);
    settings.sudden_death_health_drop = at<std::int16_t>(block, 0xD93E);
    settings.gravity = at<std::int32_t>(block, 0xD9A8);
    settings.utility_turn_limit = byte(0xD9AF);
    settings.utilities_stack = flag(0xD9AD);
    settings.crate_limit = word(0xD968);
    settings.drops_after_shot = byte(0xD9CC);
    settings.last_worm_leaves_weapons = flag(0xD94D);
    settings.max_wind = word(0xD77C);
    settings.fixed_wind = flag(0xD77E);
    settings.wind_bias = byte(0xD9A6);
    settings.plays_recording = flag(0xDB08);
    settings.recorded_online = flag(0xDB0A);
    settings.peers = flag(0xDB0C);
    settings.control_rules = byte(0xD963);
    settings.container_format = at<std::uint32_t>(block, 0xDB10);
    settings.header_format = at<std::uint32_t>(block, 0xDB14);
    settings.participant_count = byte(0x0000);
    settings.local_participant = signed_byte(0xD9DD);

    for (std::size_t participant = 0; participant < settings.participant_versions.size(); ++participant) {
        settings.participant_versions[participant] = at<std::int32_t>(block, 0x0004 + 0x50 * participant + 0x44);
    }

    settings.event_queue_count = word(0x4AB8);
    settings.setup_queue_count = word(0x4ABA);
    return settings;
}

// A block whose bytes all differ from their neighbours and from zero, so a
// field read at the wrong offset or width reads another value. On the heap:
// a block is 56 KB, and a few on a debug build's stack overflow it.
std::vector<std::uint8_t> distinct_bytes() {
    std::vector<std::uint8_t> bytes(sizeof(SettingsBlock));
    for (std::size_t index = 0; index < bytes.size(); ++index) {
        bytes[index] = static_cast<std::uint8_t>(1 + (index * 97 + index / 251) % 255);
    }

    return bytes;
}

}  // namespace

TEST_CASE("every recorded match's settings block reads into the struct and back byte for byte", "[settings_block]") {
    const auto blocks = recorded_blocks();
    REQUIRE(blocks.size() == 27);

    for (const auto& [match, bytes] : blocks) {
        INFO(match);
        REQUIRE(bytes.size() == sizeof(SettingsBlock));
        const auto fixed = std::span<const std::uint8_t>(bytes).first<sizeof(SettingsBlock)>();
        const SettingsBlock block = settings_block_of(fixed);
        CHECK(std::ranges::equal(bytes_of(block), bytes));
        CHECK(settings_of(block) == settings_at_offsets(bytes));
        CHECK(settings_from_scheme(bytes) == settings_of(block));

        // The worms' count is WA.exe's byte: the three bytes above it, which
        // wh-sim once read with it, are clear in every recording.
        for (const RosterRecord& record : block.roster) {
            CHECK(record.unused_3 == std::array<std::uint8_t, 3>{});
        }
    }
}

TEST_CASE("the recorded blocks are WA.exe's, logic 400 on the live path", "[settings_block]") {
    for (const auto& [match, bytes] : recorded_blocks()) {
        INFO(match);
        const SettingsBlock block =
            settings_block_of(std::span<const std::uint8_t>(bytes).first<sizeof(SettingsBlock)>());
        CHECK(block.logic_version == 400);
        CHECK(block.plays_recording == 0);
        CHECK(block.team_count >= 2);
        CHECK(block.roster[0].worm_count >= 1);
    }
}

TEST_CASE("each field sits where wh-sim's offsets put it, at its width", "[settings_block]") {
    const std::vector<std::uint8_t> bytes = distinct_bytes();
    const auto block = std::make_unique<SettingsBlock>(
        settings_block_of(std::span<const std::uint8_t>(bytes).first<sizeof(SettingsBlock)>()));
    CHECK(std::ranges::equal(bytes_of(*block), bytes));
    const Settings settings = settings_of(*block);
    CHECK(settings == settings_at_offsets(bytes));
    CHECK(settings_from_scheme(bytes) == settings);
}

TEST_CASE("signed fields read negative, unsigned ones do not", "[settings_block]") {
    SettingsBlock block{};
    block.max_wind = -2;
    block.walk_pause = -3;
    block.emulation_bucket = -1;
    block.cure_scope = CureScope::NOBODY;
    block.sudden_death_health_drop = -4;
    block.roster[2].player = -1;
    block.roster[2].worm_count = 0xFF;
    block.alliances[1].opening_team = -2;
    block.first_alliance = -1;
    block.local_player = -1;
    block.bounce = 1;
    block.turn_seconds = 0x8000;
    const Settings settings = settings_of(block);
    CHECK(settings.max_wind == 0xFFFE);  // Settings keeps the word's bits
    CHECK(settings.walk_pause == -3);
    CHECK(settings.emulation_bucket == -1);
    CHECK(settings.tracked_objects);
    CHECK(settings.cure_scope == CureScope::NOBODY);
    CHECK(settings.sudden_death_health_drop == -4);
    CHECK(settings.roster[2].player == -1);
    CHECK(settings.roster[2].worm_count == 0xFFu);
    CHECK(settings.alliance_opening_team[1] == -2);
    CHECK(settings.first_alliance == -1);
    CHECK(settings.local_player == -1);
    CHECK(settings.turn_seconds == 0x8000);
}

TEST_CASE("the recording, online and border bytes feed their settings", "[settings_block]") {
    SettingsBlock block{};
    CHECK_FALSE(settings_of(block).plays_recording);
    block.plays_recording = 1;
    block.recorded_online = 2;
    block.indestructible_border = 3;
    const Settings settings = settings_of(block);
    CHECK(settings.plays_recording);
    CHECK(settings.recorded_online);
    CHECK(settings.roof_without_border);
}

TEST_CASE("a map's number is the first four bytes of its name, little-endian", "[settings_block]") {
    SettingsBlock block{};
    CHECK(map_number(block) == 0);
    block.map_name[0] = 0x78;
    block.map_name[1] = 0x56;
    block.map_name[2] = 0x34;
    block.map_name[3] = 0xF2;
    block.map_name[4] = 0x11;
    CHECK(map_number(block) == static_cast<std::int32_t>(0xF2345678u));
}

TEST_CASE("blocks compare equal field by field", "[settings_block]") {
    const auto empty = std::make_unique<SettingsBlock>();
    const auto block = std::make_unique<SettingsBlock>();
    CHECK(*block == *empty);
    block->participants[12].build = 1;
    CHECK_FALSE(*block == *empty);
    *block = *empty;
    block->roster[5].worms[7].must_survive = 1;
    CHECK_FALSE(*block == *empty);
    *block = *empty;
    block->alliances[5].delays[70] = 1;
    CHECK_FALSE(*block == *empty);
    *block = *empty;
    block->playback_path[0xDF] = 1;
    CHECK_FALSE(*block == *empty);
    CHECK(Participant{} == Participant{});
    CHECK(RosterWorm{} == RosterWorm{});
    CHECK(RosterRecord{} == RosterRecord{});
    CHECK(AllianceRow{} == AllianceRow{});
}

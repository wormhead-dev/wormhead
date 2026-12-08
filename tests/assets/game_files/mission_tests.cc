// SPDX-License-Identifier: GPL-3.0-or-later
// wh::assets::read_mission: the game's keys, defaults, widths and checks in
// its order, the two queues, the teams' weapons, the scheme, and what
// [Description] Name picks.
#include <wh/assets/game_files/mission.hh>

#include <support/builtin_schemes_program.hh>

#include <catch2/catch_test_macros.hpp>

#include <array>
#include <bit>
#include <cstdint>
#include <format>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

using wh::assets::EventCode;
using wh::assets::LanguageString;
using wh::assets::MissionError;
using wh::assets::MissionFailure;
using wh::assets::MissionFile;
using wh::assets::MissionKind;
using wh::assets::MissionPicture;
using wh::assets::MissionPictureSource;
using wh::assets::MissionReadOptions;
using wh::assets::QueueEntry;
using wh::assets::SchemeOption;
using wh::ids::Weapon;

namespace {

std::vector<std::uint8_t> bytes_of(std::string_view text) {
    std::vector<std::uint8_t> bytes;

    for (const char character : text) {
        bytes.push_back(std::bit_cast<std::uint8_t>(character));
    }

    return bytes;
}

// The model's minimal mission: a human team and one CPU team.
struct MissionText {
    std::string number = "1";
    std::string winning_condition = "0";
    std::string teams = "2";
    std::string human = "NumberOfWorms=1\r\nWorm1_XPosition=10\r\n";
    std::string cpu = "TeamSkill=80\r\nNumberOfWorms=1\r\nWorm1_XPosition=5\r\n";
    std::string options{};
    std::string environment = "LandFile=data\\land.dat\r\n";
    std::string extra{};

    [[nodiscard]] std::string text() const {
        return std::format(
            "[Mission]\r\nMissionNumber={}\r\nWinningCondition={}\r\n[Description]\r\nName=5\r\n"
            "[Options]\r\n{}[Teams]\r\nTeamsInMission={}\r\n[HumanTeam]\r\n{}[CPUTeam1]\r\n{}"
            "[Enviroment]\r\n{}{}",
            number, winning_condition, options, teams, human, cpu, environment, extra);
    }
};

MissionFile read_ok(const MissionText& mission, const MissionReadOptions& options = {}) {
    auto file = wh::assets::read_mission(bytes_of(mission.text()), options);
    if (!file) {
        FAIL("read_mission failed with " << static_cast<int>(file.error().error));
    }

    return *file;
}

MissionFailure read_failure(const MissionText& mission, const MissionReadOptions& options = {}) {
    auto file = wh::assets::read_mission(bytes_of(mission.text()), options);
    REQUIRE_FALSE(file);
    return file.error();
}

MissionText with_events(std::string events) {
    MissionText mission;
    mission.extra = std::move(events);
    return mission;
}

std::string event_sections(int first, int last, std::string_view body) {
    std::string text;

    for (int number = first; number <= last; ++number) {
        text += std::format("[Event{:04}]\r\n{}", number, body);
    }

    return text;
}

std::vector<EventCode> codes(const std::vector<QueueEntry>& queue) {
    std::vector<EventCode> out;
    out.reserve(queue.size());

    for (const QueueEntry& entry : queue) {
        out.push_back(entry.code);
    }

    return out;
}

}  // namespace

// ------------------------------------------------------------------ the file

TEST_CASE("mission: the minimal mission", "[mission]") {
    const MissionFile mission = read_ok(MissionText{});
    CHECK(mission.teams_in_mission == 2);
    CHECK(mission.human_worm_count == 1);
    REQUIRE(mission.human_worms.size() == 1);
    CHECK(mission.human_worms[0].x == 10);
    CHECK(mission.human_worms[0].place_worm == 0);  // the human team's worms are not forced
    CHECK(mission.human_worms[0].energy == 100);
    REQUIRE(mission.cpu_teams.size() == 1);
    const auto& team = mission.cpu_teams[0];
    CHECK(team.skill == 80);
    CHECK(team.alliance == 1);
    CHECK_FALSE(team.sound_bank);
    CHECK(team.worm_count == 1);
    CHECK_FALSE(team.mission_vital);
    CHECK(team.name == LanguageString::TEAMNAME0);
    CHECK(team.worm_names == std::vector<LanguageString>{LanguageString::WORMNAME_0});
    REQUIRE(team.worms.size() == 1);
    CHECK(team.worms[0].place_worm == 1);  // a CPU worm with a position is placed there
    CHECK(team.worms[0].fixed_weapon == Weapon::NONE);
    CHECK(team.weapons.alliance == 1);
    CHECK(mission.human_weapons.alliance == 0);
    CHECK(mission.human_weapons.ammo.empty());
    CHECK(mission.land_file == "data\\land.dat");
    CHECK(mission.description_name == 5);
    CHECK(mission.events.empty());
    CHECK(mission.sequence.empty());
    CHECK_FALSE(mission.training_removes_skip_and_surrender);

    const auto& overrides = mission.overrides;
    CHECK(overrides.girder_radius == 400);
    CHECK(overrides.jet_pack_time_limit == 20);
    CHECK(overrides.timer_waits_for_worm == 1);
    CHECK(overrides.music == -1);
    CHECK_FALSE(overrides.wind);
    CHECK_FALSE(overrides.friction_percent);
    CHECK_FALSE(overrides.entity_friction());
    CHECK_FALSE(overrides.random_seed);
    CHECK(overrides.winning_condition == 0);
    CHECK(overrides.win_rule() == 2);
    wh::assets::MissionOverrides condition_1 = overrides;
    condition_1.winning_condition = 1;
    CHECK(condition_1.win_rule() == 3);

    REQUIRE(mission.scheme_options.size() == 17);
    CHECK(mission.scheme_options[0].option == SchemeOption::FALL_DAMAGE);
    CHECK(mission.scheme_options[3].option == SchemeOption::RETREAT_TIME);
    CHECK(mission.scheme_options[3].value == 3);
    CHECK(mission.scheme_options[6].value == 45);
    CHECK(mission.scheme_options[15].option == SchemeOption::HOT_SEAT_DELAY);
    CHECK(mission.scheme_options[15].value == 10);

    const MissionFile training = read_ok(MissionText{}, {.kind = MissionKind::TRAINING});
    CHECK(training.training_removes_skip_and_surrender);
}

TEST_CASE("mission: WA.exe's errors, in its order", "[mission]") {
    const auto error_of = [](const MissionText& mission) { return read_failure(mission).error; };
    CHECK(wh::assets::read_mission(std::vector<std::uint8_t>{}).error().error == MissionError::NUMBER_MISSING);
    MissionText mission;
    mission.number = "-1";
    CHECK(error_of(mission) == MissionError::NUMBER_MISSING);
    mission = {};
    mission.number = "0xFFFFFFFF";
    CHECK(error_of(mission) == MissionError::NUMBER_MISSING);

    mission = {};
    mission.teams = "1";
    CHECK(error_of(mission) == MissionError::NOT_ENOUGH_TEAMS);
    mission.winning_condition = "2";
    CHECK(error_of(mission) == MissionError::NOT_ENOUGH_TEAMS);
    mission.teams = "7";
    const MissionFailure too_many = read_failure(mission);
    CHECK(too_many.error == MissionError::TOO_MANY_TEAMS);
    CHECK(too_many.value == 7);

    mission = {};
    mission.human = "NumberOfWorms=9\r\n";
    CHECK(error_of(mission) == MissionError::BAD_HUMAN_WORM_COUNT);
    mission.human = "NumberOfWorms=256\r\n";
    CHECK(error_of(mission) == MissionError::BAD_HUMAN_WORM_COUNT);

    mission = {};
    mission.cpu = "TeamSkill=101\r\n";
    const MissionFailure skill = read_failure(mission);
    CHECK(skill.error == MissionError::INVALID_SKILL);
    CHECK(skill.cpu_team == 1);
    CHECK(skill.value == 101);
    mission.cpu = "TeamSkill=-1\r\n";  // compared unsigned
    CHECK(error_of(mission) == MissionError::INVALID_SKILL);
    mission.cpu = "AlliedGroup=6\r\n";
    CHECK(error_of(mission) == MissionError::INVALID_ALLIANCE);
    mission.cpu = "AlliedGroup=-1\r\n";
    CHECK(error_of(mission) == MissionError::INVALID_ALLIANCE);
    mission.cpu = "NumberOfWorms=0\r\n";
    CHECK(error_of(mission) == MissionError::INVALID_WORM_COUNT);

    mission = {};
    mission.environment = "LandFile=none\r\n";
    CHECK(error_of(mission) == MissionError::NO_LAND);
    mission.environment = "";
    CHECK(error_of(mission) == MissionError::NO_LAND);

    // The checks run in this order: the team count before the worms.
    mission = {};
    mission.teams = "9";
    mission.human = "NumberOfWorms=0\r\n";
    CHECK(error_of(mission) == MissionError::TOO_MANY_TEAMS);
}

TEST_CASE("mission: what passes although it looks wrong", "[mission]") {
    MissionText mission;
    mission.teams = "1";
    mission.winning_condition = "3";
    CHECK(read_ok(mission).cpu_teams.empty());
    mission.teams = "-5";
    mission.winning_condition = "1";
    CHECK(read_ok(mission).teams_in_mission == -5);

    mission = {};
    mission.human = "NumberOfWorms=257\r\n";  // only the low byte counts
    CHECK(read_ok(mission).human_worm_count == 1);
    mission = {};
    mission.environment = "LandFile=None\r\n";  // the compare is exact
    CHECK(read_ok(mission).land_file == "None");
    mission.environment = "LandFile=\r\n";
    CHECK(read_ok(mission).land_file.empty());
    mission.environment = "LandFile=\"none\"\r\n";  // the quotes go first
    CHECK(read_failure(mission).error == MissionError::NO_LAND);
}

TEST_CASE("mission: UTF-16 files", "[mission]") {
    const std::vector<std::uint8_t> utf16{0xFF, 0xFE, '[', 0};
    const auto failure = wh::assets::read_mission(utf16).error();
    CHECK(failure.error == MissionError::UTF16_TEXT);
    CHECK_FALSE(wh::assets::mission_error_message(MissionError::UTF16_TEXT));
}

TEST_CASE("mission: the messages WA.exe shows", "[mission]") {
    const std::array<std::pair<MissionError, LanguageString>, 10> messages{{
        {MissionError::NUMBER_MISSING, LanguageString::MISSION_NUMBER_MISMATCH},
        {MissionError::NOT_ENOUGH_TEAMS, LanguageString::MISSION_NOT_ENOUGH_TEAMS},
        {MissionError::TOO_MANY_TEAMS, LanguageString::MISSION_TOO_MANY_TEAMS},
        {MissionError::BAD_HUMAN_WORM_COUNT, LanguageString::MISSION_BAD_HUMAN_WORMCOUNT},
        {MissionError::INVALID_SKILL, LanguageString::MISSION_INVALID_SKILL},
        {MissionError::INVALID_ALLIANCE, LanguageString::MISSION_INVALID_COLOUR},
        {MissionError::INVALID_WORM_COUNT, LanguageString::MISSION_INVALID_WORMCOUNT},
        {MissionError::TOO_MANY_EVENTS, LanguageString::MISSION_TOO_MANY_TURN_EVENTS},
        {MissionError::TOO_MANY_SEQUENCE_STEPS, LanguageString::MISSION_TOO_MANY_SEQ_EVENTS},
        {MissionError::NO_LAND, LanguageString::MISSION_NO_LAND},
    }};

    for (const auto& [error, message] : messages) {
        CHECK(wh::assets::mission_error_message(error) == message);
    }
}

// ------------------------------------------------------------------ queues

TEST_CASE("mission queues: 128 entries fit only when the 128th section ends the queue", "[mission]") {
    const std::string full = event_sections(1, 128, "TypeOfEvent=13\r\n");
    const MissionFailure failure = read_failure(with_events(full));
    CHECK(failure.error == MissionError::TOO_MANY_EVENTS);
    CHECK(failure.section_number == 129);  // absent, but it passes the Retries test

    // A second [Event0128] with the EventEnd is invisible.
    CHECK(read_failure(with_events(full + "[Event0128]\r\nEventEnd=1\r\n")).error == MissionError::TOO_MANY_EVENTS);

    std::string ended = event_sections(1, 127, "TypeOfEvent=13\r\n");
    ended += "[Event0128]\r\nTypeOfEvent=13\r\nEventEnd=1\r\n";
    const MissionFile mission = read_ok(with_events(ended));
    CHECK(mission.events.size() == 128);
    CHECK(mission.events.back().section_number == 128);

    std::string steps;

    for (int number = 1; number <= 128; ++number) {
        steps += std::format("[Sequence{:04}]\r\nTypeOfEvent=3\r\n", number);
    }

    CHECK(read_failure(with_events(steps)).error == MissionError::TOO_MANY_SEQUENCE_STEPS);
}

TEST_CASE("mission queues: EventEnd", "[mission]") {
    // In the first section it ends the queue before that section is loaded.
    CHECK(read_ok(with_events("[Event0001]\r\nTypeOfEvent=13\r\nEventEnd=1\r\n")).events.empty());
    CHECK(read_ok(with_events("[Sequence0001]\r\nTypeOfEvent=3\r\nEventEnd=1\r\n")).sequence.empty());
    // Anywhere else the section is loaded first.
    const MissionFile mission =
        read_ok(with_events("[Event0002]\r\nTypeOfEvent=13\r\nEventEnd=1\r\n[Event0003]\r\nTypeOfEvent=13\r\n"));
    REQUIRE(mission.events.size() == 1);
    CHECK(mission.events[0].section_number == 2);
    CHECK(mission.events[0].code == EventCode::PLACE_MINE);
}

TEST_CASE("mission queues: Retries counts the team's failed attempts", "[mission]") {
    const MissionText mission = with_events("[Event0002]\r\nTypeOfEvent=13\r\nRetries=2\r\nEventEnd=1\r\n");
    CHECK(read_ok(mission, {.failed_attempts = 1}).events.empty());
    const MissionFile second = read_ok(mission, {.failed_attempts = 2});
    REQUIRE(second.events.size() == 1);
    CHECK(second.events[0].retries == 2);
    CHECK(read_ok(mission, {.kind = MissionKind::TRAINING, .failed_attempts = wh::assets::TRAINING_ATTEMPTS})
              .events.size() == 1);
    // Retries is signed: a negative one is always in.
    CHECK(read_ok(with_events("[Event0001]\r\nTypeOfEvent=13\r\nRetries=-3\r\n"), {.failed_attempts = -2})
              .events.size() == 1);
}

TEST_CASE("mission queues: which commands each queue keeps", "[mission]") {
    // Events keep codes 1..14: TypeOfEvent 8 is code 15 (dropped), 16 is code 6.
    MissionFile mission = read_ok(
        with_events("[Event0001]\r\nTypeOfEvent=8\r\n[Event0002]\r\nTypeOfEvent=16\r\nTurn=4\r\nEventEnd=1\r\n"));
    CHECK(codes(mission.events) == std::vector<EventCode>{EventCode::END_ROUND});
    CHECK(mission.events[0].turn == 4);
    CHECK(mission.events[0].type_of_event == 16);
    CHECK(std::holds_alternative<std::monostate>(mission.events[0].payload));
    // Sequences keep 1..7 and 15..17: TypeOfEvent 4 is code 8 (dropped), 8 is code 15.
    mission = read_ok(
        with_events("[Sequence0001]\r\nTypeOfEvent=4\r\n[Sequence0002]\r\nTypeOfEvent=8\r\nTurn=9\r\nEventEnd=1\r\n"));
    CHECK(codes(mission.sequence) == std::vector<EventCode>{EventCode::UNKNOWN_15});
    CHECK(mission.sequence[0].turn == 0);  // sequences have no Turn
    // TypeOfEvent 11 is code 19, past both ranges.
    mission = read_ok(with_events("[Sequence0001]\r\nTypeOfEvent=11\r\n[Sequence0002]\r\nEventEnd=1\r\n"));
    CHECK(mission.sequence.empty());
    // Out-of-range types become NONE and are dropped by both.
    mission = read_ok(with_events("[Event0001]\r\nTypeOfEvent=19\r\n[Event0002]\r\nTypeOfEvent=-1\r\nEventEnd=1\r\n"));
    CHECK(mission.events.empty());

    CHECK(wh::assets::event_code(0) == EventCode::NONE);
    CHECK(wh::assets::event_code(1) == EventCode::PLACE_WEAPON_CRATE);
    CHECK(wh::assets::event_code(11) == EventCode::UNKNOWN_19);
    CHECK(wh::assets::event_code(12) == EventCode::JUMP_TO_TURN);
    CHECK(wh::assets::event_code(18) == EventCode::CLEAR_FLAG);
    CHECK(wh::assets::event_code(19) == EventCode::NONE);
}

TEST_CASE("mission queues: the payloads", "[mission]") {
    const MissionFile mission = read_ok(with_events(
        "[Event0001]\r\nTypeOfEvent=1\r\nPlaceWeapon_Bonus_Points=5\r\nPlaceWeapon_Bonus_TurnExtension=7\r\n"
        "PlaceWeapon_XPosition=-1\r\nPlaceWeapon_YPosition=70000\r\nPlaceWeapon_Contents=30\r\n"
        "PlaceWeapon_OnGround=2\r\nPlaceWeapon_Marked=1\r\nPlaceWeapon_Ammo=3\r\n"
        "[Event0002]\r\nTypeOfEvent=2\r\nPlaceHealth_XPosition=12\r\nPlaceHealth_Vital=1\r\n"
        "[Event0003]\r\nTypeOfEvent=3\r\nPlaceTarget_TargetType=2\r\nPlaceTarget_FallSpeed=-4\r\n"
        "[Event0004]\r\nTypeOfEvent=13\r\nPlaceMine_XPosition=100\r\nPlaceMine_OnGround=7\r\n"
        "[Event0005]\r\nTypeOfEvent=14\r\nPlaceDrum_YPosition=-3\r\n"
        "[Event0006]\r\nTypeOfEvent=10\r\nText_String_Index=116\r\n"
        "[Event0007]\r\nTypeOfEvent=10\r\nText_String_Index=117\r\n"
        "[Event0008]\r\nTypeOfEvent=12\r\nSetEventTurn_TurnNumber=3\r\n"
        "[Event0009]\r\nTypeOfEvent=1\r\nEventEnd=1\r\n"));
    REQUIRE(mission.events.size() == 9);

    const auto& weapon = std::get<wh::assets::PlaceWeaponCrate>(mission.events[0].payload);
    CHECK(weapon.bonus.points == 5);
    CHECK(weapon.bonus.turn_extension == 7);
    CHECK(weapon.x == -1);
    CHECK(weapon.y == 4464);  // 70000 in 16 bits
    CHECK(weapon.contents == Weapon::ARMAGEDDON);  // file weapon 30
    CHECK(weapon.on_ground);
    CHECK(weapon.marked);
    CHECK_FALSE(weapon.vital);
    CHECK(weapon.ammo == 3);

    const auto& health = std::get<wh::assets::PlaceHealthCrate>(mission.events[1].payload);
    CHECK(health.x == 12);
    CHECK(health.health == 15);
    CHECK(health.vital);

    const auto& target = std::get<wh::assets::PlaceTarget>(mission.events[2].payload);
    CHECK(target.target_type == 0);  // 2 is out of range
    CHECK(target.fall_speed == -4);

    const auto& mine = std::get<wh::assets::PlaceObject>(mission.events[3].payload);
    CHECK(mine.x == 100);
    CHECK(mine.on_ground == 7);  // raw
    CHECK(std::get<wh::assets::PlaceObject>(mission.events[4].payload).y == -3);
    CHECK(mission.events[4].code == EventCode::PLACE_DRUM);

    CHECK(std::get<wh::assets::ShowText>(mission.events[5].payload).text == LanguageString::EVENTTEXT_116);
    CHECK(std::get<wh::assets::ShowText>(mission.events[6].payload).text == LanguageString::EVENTTEXT_0);
    CHECK(std::get<wh::assets::JumpToTurn>(mission.events[7].payload).turn == 3);

    // The crate defaults: a bazooka with one shot.
    const auto& defaults = std::get<wh::assets::PlaceWeaponCrate>(mission.events[8].payload);
    CHECK(defaults.contents == Weapon::BAZOOKA);
    CHECK(defaults.ammo == 1);
}

TEST_CASE("mission queues: texts once the language is known", "[mission]") {
    const std::string long_text(130, 'x');
    CHECK(wh::assets::event_text(long_text) == std::string(127, 'x'));
    CHECK(wh::assets::event_text("short") == "short");
    const MissionFile mission = read_ok(
        with_events("[Sequence0001]\r\nTypeOfEvent=10\r\nText_String_Index=1\r\n[Sequence0002]\r\nTypeOfEvent=10\r\n"
                    "[Sequence0003]\r\nTypeOfEvent=3\r\nEventEnd=1\r\n"));
    REQUIRE(mission.sequence.size() == 3);
    const auto kept = wh::assets::drop_long_sequence_texts(mission.sequence, [&long_text](LanguageString text) {
        return text == LanguageString::EVENTTEXT_1 ? std::string_view(long_text) : std::string_view("hi");
    });
    REQUIRE(kept.size() == 2);
    CHECK(kept[0].section_number == 2);
    CHECK(kept[1].section_number == 3);
}

// ------------------------------------------------------------------ teams

TEST_CASE("mission teams: the CPU team keys", "[mission]") {
    MissionText text;
    text.cpu =
        "TeamSkill=0\r\nAlliedGroup=0\r\nSoundBank=\"1\"\r\nNumberOfWorms=2\r\nMissionVital=5\r\nTeamNameNumber=10\r\n"
        "Worm1_NameNumber=11\r\nWorm2_NameNumber=12\r\nWorm1_FixedWeapon=30\r\nWorm2_FixedWeapon=69\r\n"
        "Worm1_ActionRadius=70000\r\nWorm2_Energy=300\r\nWorm2_DeseasePoints=5\r\nWorm2_ArtileryMode=11\r\n"
        "Worm2_Vital=1\r\n";
    const MissionFile mission = read_ok(text);
    const auto& team = mission.cpu_teams[0];
    CHECK(team.skill == 0);
    CHECK(team.alliance == 0);
    CHECK(team.sound_bank == "1");
    CHECK(team.worm_count == 2);
    CHECK(team.mission_vital);
    CHECK(team.name == LanguageString::TEAMNAME10);
    CHECK(team.worm_names == std::vector<LanguageString>{LanguageString::WORMNAME_11, LanguageString::WORMNAME_0});
    REQUIRE(team.worms.size() == 2);
    CHECK(team.worms[0].fixed_weapon == Weapon::ARMAGEDDON);
    CHECK(team.worms[1].fixed_weapon == Weapon::NONE);
    CHECK(team.worms[0].action_radius == 4464);
    CHECK(team.worms[0].place_worm == 0);  // no position
    text.cpu = "NumberOfWorms=1\r\nWorm1_YPosition=12\r\n";
    CHECK(read_ok(text).cpu_teams[0].worms[0].place_worm == 1);  // y alone is a position
    CHECK(team.worms[1].energy == 300);
    CHECK(team.worms[1].disease_points == 5);
    CHECK(team.worms[1].artillery_mode == 11);
    CHECK(team.worms[1].vital == 1);
    CHECK(team.weapons.alliance == 0);

    text.cpu = "SoundBank=\r\n";  // present and empty: not the language's bank
    CHECK(read_ok(text).cpu_teams[0].sound_bank == "");
    text.cpu = "TeamNameNumber=11\r\nSoundBank=" + std::string(70, 'b') + "\r\n";
    const MissionFile cut = read_ok(text);
    CHECK(cut.cpu_teams[0].name == LanguageString::TEAMNAME0);
    CHECK(cut.cpu_teams[0].sound_bank == std::string(64, 'b'));
}

TEST_CASE("mission teams: ammo and delays", "[mission]") {
    MissionText text;
    text.human =
        "NumberOfWorms=1\r\nAmmo_Armageddon=2\r\nAmmo_Grenade=-1\r\nAmmo_Bazooka=0\r\nAmmo_Mortar=-2\r\n"
        "Delay_Bazooka=3\r\nDelay_Armageddon=70000\r\nDelay_SuicideBomber=1\r\n";
    const MissionFile mission = read_ok(text);
    const auto& weapons = mission.human_weapons;
    REQUIRE(weapons.ammo.size() == 4);
    // In WA.exe's order: Mortar, Grenade, then Armageddon twice.
    CHECK(weapons.ammo[0].kind == Weapon::MORTAR);
    CHECK(weapons.ammo[0].value == -2);
    CHECK(weapons.ammo[1].kind == Weapon::GRENADE);
    CHECK(weapons.ammo[2].kind == Weapon::ARMAGEDDON);
    CHECK(weapons.ammo[3].kind == Weapon::ARMAGEDDON);
    CHECK(weapons.delays[wh::ids::weapon_index(Weapon::BAZOOKA)] == 3);
    CHECK(weapons.delays[wh::ids::weapon_index(Weapon::ARMAGEDDON)] == 4464);
    CHECK(weapons.delays[wh::ids::weapon_index(Weapon::SUICIDE_BOMBER)] == 1);

    std::array<std::uint16_t, wh::ids::WEAPON_COUNT> ammo{};
    std::array<std::uint16_t, wh::ids::WEAPON_COUNT> delays{};
    ammo[wh::ids::weapon_index(Weapon::MORTAR)] = 5;
    ammo[wh::ids::weapon_index(Weapon::ARMAGEDDON)] = 1;
    delays.fill(9);
    wh::assets::apply_team_weapons(weapons, ammo, delays);
    CHECK(ammo[wh::ids::weapon_index(Weapon::MORTAR)] == 3);
    CHECK(ammo[wh::ids::weapon_index(Weapon::GRENADE)] == 0xFFFF);
    CHECK(ammo[wh::ids::weapon_index(Weapon::ARMAGEDDON)] == 5);  // 1 + 2 + 2
    CHECK(delays[wh::ids::weapon_index(Weapon::BAZOOKA)] == 3);
    CHECK(delays[wh::ids::weapon_index(Weapon::HOMING_MISSILE)] == 0);  // a missing key writes 0
    CHECK(delays[wh::ids::weapon_index(Weapon::SKIP_GO)] == 9);         // no key: untouched
    CHECK(delays[0] == 9);

    CHECK(wh::assets::apply_ammo(3, 2) == 5);
    CHECK(wh::assets::apply_ammo(3, -1) == 0xFFFF);
    CHECK(wh::assets::apply_ammo(0xFFFF, 4) == 0xFFFF);
    CHECK(wh::assets::apply_ammo(1, -2) == 0xFFFF);
    CHECK(wh::assets::apply_ammo(5, 0) == 5);
}

// ------------------------------------------------------------------ settings

TEST_CASE("mission: the match settings it writes", "[mission]") {
    MissionText text;
    text.options =
        "FallDamage=300\r\nSuddenDeathWaterRise=5\r\nSuddenDeathWormDamage=70000\r\nGirderRadius=0\r\n"
        "WeaponsDontEndTurn=1\r\nLossOfControlDoesntEndTurn=1\r\nTurnEndFinishesGame=1\r\nJetPackTimeLimit=90\r\n"
        "Sheep=1\r\nScore=3\r\nPauseTimerWhileFiring=0\r\nRoundTime=-99\r\n";
    text.environment =
        "LandFile=data\\land.dat\r\nWind=-1\r\nFixedWind=-35\r\nFriction=96\r\nIndestructableBorder=1\r\n"
        "IndestructableLandscape=1\r\nLogicRandomSeed=3482743\r\nAlliedGroupToGoFirst=2\r\nSound=0\r\n";
    text.winning_condition = "3";
    const MissionFile mission = read_ok(text);
    const auto& overrides = mission.overrides;
    CHECK(overrides.fall_damage == 44);  // 300 in a byte
    CHECK(overrides.water_rise_per_turn == 5);
    CHECK(overrides.sudden_death_health_drop == 4464);
    CHECK(overrides.girder_radius == 0);
    CHECK(overrides.wind == -1);
    CHECK(overrides.fixed_wind == 0xFFDD);
    CHECK(overrides.friction_percent == 96);
    CHECK(overrides.entity_friction() == 62914U);  // (96 << 16) / 100
    CHECK(overrides.roof_without_border == 1);
    CHECK(overrides.indestructible_land == 1);
    CHECK(overrides.random_seed == 3482743U);
    CHECK(overrides.first_alliance == 2);
    CHECK(overrides.music == 0);
    CHECK(overrides.winning_condition == 3);
    CHECK(overrides.win_rule() == 3);
    CHECK(overrides.shots_keep_turn == 1);
    CHECK(overrides.hurt_keeps_turn == 1);
    CHECK(overrides.round_ends_with_turn == 1);
    CHECK(overrides.jet_pack_time_limit == 90);
    CHECK(overrides.sheep_heaven == 1);
    CHECK(overrides.score == 3);
    CHECK(overrides.timer_waits_for_worm == 0);
    CHECK(mission.scheme_options[0].value == 44);
    CHECK(mission.scheme_options[5].option == SchemeOption::ROUND_TIME);
    CHECK(mission.scheme_options[5].value == 0x9D);  // -99

    text.winning_condition = "7";
    text.environment = "LandFile=x\r\nWind=\r\nFriction=\"\"\r\n";
    const MissionFile other = read_ok(text);
    CHECK(other.overrides.winning_condition == -1);
    CHECK(other.overrides.win_rule() == 2);
    CHECK_FALSE(other.overrides.wind);  // empty: the setup's
    CHECK_FALSE(other.overrides.friction_percent);
    text.environment = "LandFile=x\r\nWind=130\r\n";
    CHECK(read_ok(text).overrides.wind == -126);  // the low byte, signed
}

TEST_CASE("mission: the scheme", "[mission]") {
    MissionText text;
    text.options = "TurnTime=20\r\nMineFuse=4\r\nEnableSecretWeapons=0\r\n";
    const MissionFile mission = read_ok(text);
    const auto scheme = wh::assets::mission_scheme(wh::assets::test::made_builtin_schemes(), mission);
    const auto builtin = wh::assets::test::made_builtin_schemes().load(wh::assets::MISSION_SCHEME_INDEX);
    CHECK(scheme.option(SchemeOption::TURN_TIME) == 20);
    CHECK(scheme.option(SchemeOption::MINE_DELAY) == 4);
    CHECK(scheme.option(SchemeOption::SUPER_WEAPONS) == 0);
    CHECK(scheme.option(SchemeOption::RETREAT_TIME) == 3);
    CHECK(scheme.option(SchemeOption::ROUND_TIME) == 30);
    CHECK(scheme.weapon(wh::assets::SchemeWeapon::NINJA_ROPE).power == 4);
    // Everything the file does not set is the built-in scheme's.
    CHECK(scheme.option(SchemeOption::STOCKPILING) == builtin.option(SchemeOption::STOCKPILING));
    CHECK(scheme.weapon(wh::assets::SchemeWeapon::BAZOOKA) == builtin.weapon(wh::assets::SchemeWeapon::BAZOOKA));
}

// ------------------------------------------------------- what Name picks

TEST_CASE("mission description: paths, titles, briefings", "[mission]") {
    CHECK(wh::assets::mission_file_path("Data", MissionKind::MISSION, 7) == "Data\\Mission\\mission7.wam");
    CHECK(wh::assets::mission_file_path("D:\\Data", MissionKind::TRAINING, 11) == "D:\\Data\\Mission\\training11.wam");

    CHECK(wh::assets::mission_title(MissionKind::MISSION, 1, false) == LanguageString::MISSION_NAME_1);
    CHECK(wh::assets::mission_title(MissionKind::MISSION, 33, false) == LanguageString::MISSION_NAME_33);
    CHECK(wh::assets::mission_title(MissionKind::MISSION, 0, false) == LanguageString::MISSION_NO_MISSION);
    CHECK(wh::assets::mission_title(MissionKind::MISSION, 49, false) == LanguageString::MISSION_NO_MISSION);
    CHECK(wh::assets::mission_title(MissionKind::MISSION, -1, false) == LanguageString::MISSION_NO_MISSION);
    CHECK(wh::assets::mission_title(MissionKind::TRAINING, 1, false) == LanguageString::TRAINING_TEXT1);
    CHECK(wh::assets::mission_title(MissionKind::TRAINING, 11, false) == LanguageString::TRAINING_COMBO_ENTRIES_1);
    CHECK(wh::assets::mission_title(MissionKind::TRAINING, 15, false) == LanguageString::TRAINING_COMBO_ENTRIES_5_CD);
    CHECK(wh::assets::mission_title(MissionKind::TRAINING, 15, true) == LanguageString::TRAINING_COMBO_ENTRIES_5_STEAM);
    CHECK(wh::assets::mission_title(MissionKind::TRAINING, -33, false) == LanguageString::MISSION_NO_MISSION);
    CHECK(wh::assets::mission_briefing(MissionKind::MISSION, 1) == LanguageString::MISSION_DETAIL_1);
    CHECK(wh::assets::mission_briefing(MissionKind::TRAINING, 15) == LanguageString::TRAINING_TRAIN_DETAILS_5);
    CHECK(wh::assets::mission_briefing(MissionKind::TRAINING, 16) == LanguageString::MISSION_NO_MISSION);

    CHECK(wh::assets::mission_thumbnail_path(MissionKind::MISSION, 22) == "graphics\\missionmenu\\thumb22.bmp");
    CHECK(wh::assets::mission_thumbnail_path(MissionKind::TRAINING, 3) == "graphics\\missionmenu\\thumb0.bmp");

    auto profile = wh::assets::Profile::parse(bytes_of("[description]\r\nname=-4\r\n"));
    REQUIRE(profile);
    CHECK(wh::assets::description_name(*profile) == -4);
}

TEST_CASE("mission description: the map picture", "[mission]") {
    const auto picture = [](MissionKind kind, std::int32_t name, std::int32_t version = 500, bool exists = false) {
        return wh::assets::mission_picture(kind, name, version, exists);
    };
    const auto path = [](const MissionPicture& found) { return wh::assets::mission_picture_path("Data", found); };
    CHECK(path(picture(MissionKind::MISSION, 22)) == "Data\\Image\\Pumpkins.img");
    CHECK(path(picture(MissionKind::MISSION, 6)) == "Data\\Mission\\mission6.img");
    CHECK(path(picture(MissionKind::TRAINING, 1)) == "Data\\Mission\\training1.img");
    CHECK(path(picture(MissionKind::TRAINING, 11)) == "Data\\Image\\Mars.img");
    CHECK(path(picture(MissionKind::TRAINING, -5)) == "Data\\Image\\City.img");  // a mission's picture
    CHECK(picture(MissionKind::MISSION, 0).source == MissionPictureSource::NONE);
    CHECK(picture(MissionKind::MISSION, 34).source == MissionPictureSource::NONE);
    CHECK(picture(MissionKind::TRAINING, 17).source == MissionPictureSource::NONE);
    CHECK(path(picture(MissionKind::MISSION, 0)).empty());
    CHECK(path(picture(MissionKind::MISSION, 17, 32, true)) == "Data\\Mission\\mission17.img");
    CHECK(path(picture(MissionKind::MISSION, 17, 32, false)) == "Data\\Image\\MPSLogo.img");
    CHECK(path(picture(MissionKind::MISSION, 17, 33, true)) == "Data\\Image\\MPSLogo.img");
    CHECK(path(picture(MissionKind::MISSION, 27)) == "Data\\Image\\T17Space.img");
}

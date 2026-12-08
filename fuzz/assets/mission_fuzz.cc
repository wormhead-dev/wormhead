// SPDX-License-Identifier: GPL-3.0-or-later
// libFuzzer target for wh::assets profile and mission files. The input is
// parsed as a profile and read as a mission and as a training file at two
// attempt counts. A profile finds the first section and key it lists; a
// mission that reads stays inside WA.exe's limits (teams, worms, alliances,
// queues) and its queues only hold the commands each keeps.
#include <wh/assets/game_files/mission.hh>

#include <support/builtin_schemes_program.hh>

#include <algorithm>
#include <cstdint>
#include <exception>
#include <span>
#include <string>

namespace assets = wh::assets;

namespace {

void require(bool condition) {
    if (!condition) {
        std::terminate();
    }
}

void check_profile(const assets::Profile& profile) {
    for (const assets::ProfileSection& section : profile.sections()) {
        const assets::ProfileSection* const first = profile.find_section(section.name);
        require(first != nullptr && first <= &section);

        if (first != &section || section.keys.empty()) {
            continue;
        }

        const auto value = profile.value(section.name, section.keys.front().name);
        require(value.has_value());
        static_cast<void>(profile.get_int(section.name, section.keys.front().name, -7));
        require(profile.get_string(section.name, section.keys.front().name, "DEF", 16).size() < 16);
    }
}

void check_mission(const assets::MissionFile& mission) {
    require(mission.human_worm_count >= 1 && mission.human_worm_count <= assets::MAX_TEAM_WORMS);
    require(mission.human_worms.size() == mission.human_worm_count);
    require(mission.teams_in_mission <= assets::MAX_MISSION_TEAMS);
    require(mission.cpu_teams.size() + 1 == static_cast<std::size_t>(std::max(mission.teams_in_mission, 1)));

    for (const assets::CpuTeam& team : mission.cpu_teams) {
        require(team.skill <= 100 && team.alliance < assets::MISSION_ALLIANCE_COUNT);
        require(team.worms.size() == team.worm_count && team.worm_names.size() == team.worm_count);
        require(!team.sound_bank || team.sound_bank->size() < assets::SOUND_BANK_BUFFER);
    }

    require(mission.events.size() <= assets::MAX_QUEUE_ENTRIES && mission.sequence.size() <= assets::MAX_QUEUE_ENTRIES);

    for (const assets::QueueEntry& entry : mission.events) {
        require(entry.code >= assets::EventCode::PLACE_MINE && entry.code <= assets::EventCode::JUMP_TO_TURN);
    }

    for (const assets::QueueEntry& entry : mission.sequence) {
        require((entry.code >= assets::EventCode::PLACE_MINE && entry.code <= assets::EventCode::SHOW_TEXT) ||
                (entry.code >= assets::EventCode::UNKNOWN_15 && entry.code <= assets::EventCode::RESTART_SEQUENCE));
    }

    require(mission.land_file != "none" && mission.land_file.size() < assets::LAND_FILE_BUFFER);
    require(mission.overrides.winning_condition >= -1 && mission.overrides.winning_condition <= 3);
    static_cast<void>(assets::mission_scheme(wh::assets::test::made_builtin_schemes(), mission));
    static_cast<void>(assets::mission_title(assets::MissionKind::MISSION, mission.description_name, true));
    static_cast<void>(assets::mission_picture_path(
        "Data", assets::mission_picture(assets::MissionKind::TRAINING, mission.description_name, 500, false)));
}

}  // namespace

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size);

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size) {
    const std::span<const std::uint8_t> input(data, size);
    const auto profile = assets::Profile::parse(input);
    if (!profile) {
        return 0;
    }

    check_profile(*profile);

    for (const auto kind : {assets::MissionKind::MISSION, assets::MissionKind::TRAINING}) {
        for (const std::int32_t attempts : {0, assets::TRAINING_ATTEMPTS}) {
            const auto mission = assets::read_mission(*profile, {.kind = kind, .failed_attempts = attempts});
            if (mission) {
                check_mission(*mission);
            } else {
                require(mission.error().error == assets::MissionError::UTF16_TEXT ||
                        assets::mission_error_message(mission.error().error).has_value());
            }
        }
    }

    return 0;
}

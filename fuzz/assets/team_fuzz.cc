// SPDX-License-Identifier: GPL-3.0-or-later
// libFuzzer target for wh::assets teams. A team file that reads writes
// back to a file that reads to the same teams (and to the input itself when
// nothing was clamped, dropped or ignored); a failure keeps exactly the
// teams before the record it stopped in; a scrambled file descrambles to
// one starting "WG". The input is also read as a flag and a grave BMP.
#include <wh/assets/game_files/team.hh>

#include <algorithm>
#include <cstdint>
#include <exception>
#include <span>
#include <vector>

namespace assets = wh::assets;

namespace {

void require(bool condition) {
    if (!condition) {
        std::terminate();
    }
}

constexpr std::size_t VERSION_OFFSET = 4;

void check_read(std::span<const std::uint8_t> input) {
    const auto read = assets::read_team_file(input);
    if (!read) {
        require(read.error().partial.teams.size() == read.error().team);
        require(read.error().team < assets::MAX_STORED_TEAMS);

        if (read.error().error == assets::TeamFileError::SCRAMBLED) {
            const auto descrambled = assets::descramble_team_file(input, input[0]);
            require(descrambled.size() == input.size());
            require(descrambled[0] == 'W' && descrambled[1] == 'G');
            const auto reread = assets::read_team_file(descrambled);
            require(reread || reread.error().error != assets::TeamFileError::SCRAMBLED);
        }

        return;
    }

    require(read->file.teams.size() <= assets::MAX_STORED_TEAMS);
    std::size_t record_bytes = 0;

    for (const assets::Team& team : read->file.teams) {
        require(team.custom_grave.has_value() == (team.grave < 0));
        record_bytes += team.record_size();
        static_cast<void>(assets::check_team(team));
    }

    require(assets::TEAM_FILE_HEADER_SIZE + record_bytes <= input.size());

    const auto written = assets::write_team_file(read->file);
    require(written.has_value());
    require(written->size() == assets::TEAM_FILE_HEADER_SIZE + record_bytes);
    const auto again = assets::read_team_file(*written);
    require(again.has_value());
    require(again->file.teams == read->file.teams);
    require(again->file.unlocks == read->file.unlocks);
    require(again->file.missions_won == read->file.missions_won);
    require(again->warnings.empty());

    if (read->warnings.empty() && input[VERSION_OFFSET] == assets::TEAM_FILE_WRITER_VERSION) {
        require(std::ranges::equal(*written, input));
    }
}

}  // namespace

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size);

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size) {
    const std::span<const std::uint8_t> input(data, size);
    check_read(input);
    // A full colour table puts the pixels after 54 header and 1024 table bytes.
    constexpr std::size_t FULL_FLAG_FILE = 54 + 1024 + assets::FlagPicture::WIDTH * assets::FlagPicture::HEIGHT;

    if (const auto flag = assets::read_flag_picture(input)) {
        require(flag->short_colour_table || input.size() >= FULL_FLAG_FILE);
    }

    constexpr std::size_t FULL_GRAVE_FILE = 54 + 1024 + assets::GravePicture::WIDTH * assets::GravePicture::HEIGHT;

    if (const auto grave = assets::read_grave_picture(input)) {
        require(grave->short_colour_table || input.size() >= FULL_GRAVE_FILE);
    }

    return 0;
}

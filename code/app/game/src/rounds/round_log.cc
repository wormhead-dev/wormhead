// SPDX-License-Identifier: GPL-3.0-or-later
#include <rounds/round_log.hh>

#include <files/write_failure.hh>

#include <wh/game/rounds/recording_name.hh>
#include <wh/match_engine/recording.hh>
#include <wh/match_setup/replay_request.hh>
#include <wh/sim/setup/team_choice.hh>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <format>
#include <optional>
#include <span>
#include <string>
#include <variant>
#include <vector>

namespace wh::game {

namespace {

// What WA.exe puts before this machine's player's name.
constexpr std::uint8_t OWN_MARK = '@';

// A team's name as the set-up carries it: a counted name whole, an old raw
// one up to its terminator.
std::vector<std::uint8_t> name_bytes(const sim::setup::TeamChoice::Name& name) {
    if (const auto* counted = std::get_if<std::vector<std::uint8_t>>(&name)) {
        return *counted;
    }

    const auto& raw = std::get<std::array<std::uint8_t, 17>>(name);
    return {raw.begin(), std::ranges::find(raw, std::uint8_t{0})};
}

}  // namespace

std::vector<std::vector<std::uint8_t>> RoundLog::participants() const {
    const sim::setup::MatchRequest& request = round_.request;
    std::vector<std::vector<std::uint8_t>> names;
    if (round_.kind == RecordingKind::OFFLINE) {
        for (const auto& team : request.teams) {
            if (team) {
                names.push_back(name_bytes(team->name));
            }
        }

        return names;
    }

    for (std::size_t slot = 0; slot < request.players.size(); ++slot) {
        if (const auto& player = request.players[slot]) {
            std::vector<std::uint8_t>& name = names.emplace_back();
            if (slot == request.local_slot) {
                name.push_back(OWN_MARK);
            }

            name.insert(name.end(), player->name.begin(), std::ranges::find(player->name, std::uint8_t{0}));
        }
    }

    return names;
}

std::expected<SavedRecording, std::string> RoundLog::save(const filesystem::GameFolder& folder,
                                                          std::span<const sim::Command> recorded) const {
    // The header carries the time the recording started, as time() counts it.
    const auto header = match_setup::header_from_request(round_.request, static_cast<std::uint32_t>(round_.started));
    const auto bytes = match_engine::write_recording(header, round_.map_block, recorded, round_.wormhead_rules);
    if (!bytes) {
        return std::unexpected("the round's commands don't make a recording");
    }

    // The first round's name has no round in it until a second is played;
    // the later ones count from 2.
    const auto names = participants();
    SavedRecording saved{
        .name = recording_name(round_.started, round_.kind, names, round_.before == 0 ? 0 : round_.before + 1),
        .first_round_name = {}};
    if (round_.before == 0) {
        saved.first_round_name = recording_name(round_.started, round_.kind, names, 1);
    }

    const std::optional<std::string> narrow = filesystem::narrow_file_name(saved.name);
    if (!narrow) {
        return std::unexpected(std::format("the system can't name a file \"{}\"", saved.name));
    }

    if (const auto written = folder.save(std::format("{}\\{}", RECORDINGS_FOLDER, *narrow), *bytes); !written) {
        return std::unexpected(write_failure(saved.name, "written", written.error()));
    }

    return saved;
}

}  // namespace wh::game

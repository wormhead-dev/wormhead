// SPDX-License-Identifier: GPL-3.0-or-later
// libFuzzer target for wh::protocol::lobby's message readers. The input is one
// host message; every reader runs on it. Checks: no crash or sanitizer
// report, and every message a reader takes means what WA.exe's checks allow
// (rows and teams within their ranges, texts that fit their fields, map
// pieces within their files), and reads back the same from the message its
// builder makes of it.
#include <wh/protocol/lobby/messages.hh>

#include <algorithm>
#include <cstdint>
#include <exception>
#include <span>
#include <string>
#include <vector>

namespace lobby = wh::protocol::lobby;

namespace {

// A broken invariant ends the run; libFuzzer reports it as a crash.
void require(bool condition) {
    if (!condition) {
        std::terminate();
    }
}

bool same_list(const lobby::PlayerList& left, const lobby::PlayerList& right) {
    return left.own_row == right.own_row && left.rows == right.rows && left.players == right.players &&
           left.unknown_1 == right.unknown_1 && left.teams == right.teams;
}

}  // namespace

// libFuzzer calls it; declared first for -Wmissing-prototypes.
extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size);

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size) {
    const std::span<const std::uint8_t> message(data, size);
    static_cast<void>(lobby::opcode_of(message));

    if (const auto flag = lobby::read_ready_flag(message)) {
        require(lobby::read_ready_flag(lobby::ready_flag(*flag)) == *flag);
    }

    if (const auto join = lobby::read_join_request(message)) {
        require(!join->nick || join->nick->size() <= 16);
        require(join->versions.has_value() == (message.size() != lobby::OLD_JOIN_SIZE));
        require(lobby::same_game_id(*join, std::string(join->game_id.begin(), join->game_id.end())));
    }

    if (const auto player = lobby::read_joining_player(message)) {
        require(!player->nick || player->nick->size() <= 16);
        require(!player->league || player->league->size() <= 40);
        require(player->blob[lobby::VERSION_BLOB_SIZE - 1] == 0);

        for (const std::uint32_t address : {0U, 0x0100007FU}) {
            const lobby::VersionRecord record =
                lobby::decode_version_info(lobby::host_version_blob(player->blob, 500, address));
            require(record.version == 500);
            require(address == 0 || (record.normalised && record.address == address));
        }
    }

    if (const auto password = lobby::read_password_answer(message)) {
        require(!*password || (*password)->size() <= 16);
    }

    if (const auto word = lobby::read_word_message(message)) {
        require(lobby::read_word_message(lobby::word_message(lobby::Opcode::RETURNED, *word)) == *word);
    }

    if (const auto rows = lobby::read_returned_rows(message)) {
        require(lobby::read_returned_rows(lobby::returned_rows(*rows)) == *rows);
    }

    if (const auto version = lobby::read_accepted(message); version && *version) {
        require(**version >= 59);
    }

    for (const std::int32_t version : {120, 500}) {
        if (const auto list = lobby::read_player_list(message, version)) {
            require(list->own_row >= 1 && list->own_row <= 12);
            require(list->players >= 1 && list->players <= lobby::PLAYER_ROWS && list->teams <= lobby::TEAM_SLOTS);
            require(std::ranges::all_of(
                list->rows, [version](const lobby::PlayerRow& player) { return lobby::row_valid(player, version); }));
            require(same_list(lobby::read_player_list(lobby::player_list(*list), version).value(), *list));
        }
    }

    if (const auto team = lobby::read_team(message)) {
        require(team->slot >= 0 && static_cast<std::size_t>(team->slot) < lobby::TEAM_SLOTS);
        require(team->team[lobby::team::WORMS] >= 1 && team->team[lobby::team::WORMS] <= 8);
        const auto back = lobby::read_team(lobby::team_message(*team)).value();
        require(back.slot == team->slot && back.team == team->team);
    }

    if (const auto scheme = lobby::read_scheme(message)) {
        require(scheme->length == message.size() && scheme->bytes.size() + 9 == message.size());
    }

    if (const auto index = lobby::read_builtin_scheme(message)) {
        require(*index >= 1 && *index <= 17);
    }

    if (const auto player = lobby::read_player_joined(message)) {
        require(player->nick.size() <= 16 && player->league.size() <= 40 && player->blob.back() == 0);
    }

    if (const auto name = lobby::read_team_removed(message)) {
        require(name->size() <= 16 && name->size() + 5 <= message.size());
    }

    if (lobby::read_option(message)) {
        require(message.size() >= 5);
    }

    if (const auto step = lobby::read_team_step(message)) {
        require(step->slot < lobby::TEAM_SLOTS);
    }

    if (const auto row = lobby::read_player_left(message)) {
        require(*row >= 1 && *row <= 12);
    }

    if (const auto added = lobby::read_team_added(message)) {
        require(added->name.size() <= 16);
        const lobby::TeamData team = lobby::team_from_added(added->bytes, 0, 3);
        require(team[lobby::team::ACTIVE] == 1);
    }

    for (const std::int32_t version : {1, 500}) {
        if (const auto start = lobby::read_start(message, version)) {
            require(!start->logic_version || (*start->logic_version >= -4 && *start->logic_version <= 500));
        }
    }

    if (const auto map = lobby::read_map(message)) {
        require(map->text.size() <= 32);
    }

    if (const auto file = lobby::read_map_file(message)) {
        require(file->size() + 8 <= message.size());
    }

    if (const auto chunk = lobby::read_map_chunk(message)) {
        const auto length = static_cast<std::int64_t>(chunk->data.size());
        require(chunk->offset >= 0 && chunk->offset + length <= chunk->total);
        const auto back = lobby::read_map_chunk(lobby::map_chunk(chunk->total, chunk->offset, chunk->data)).value();
        require(back.total == chunk->total && back.offset == chunk->offset && back.data == chunk->data);
    }

    if (const auto line = lobby::read_chat(message)) {
        require(line->split || (line->type.empty() && line->from.empty() && line->to.empty()));
    }

    if (const auto rules = lobby::read_wormhead_greeting(message)) {
        require(lobby::read_wormhead_greeting(lobby::wormhead_greeting(*rules).value()) == *rules);
    }

    if (const auto rules = lobby::read_wormhead_rules(message)) {
        require(lobby::read_wormhead_rules(lobby::wormhead_rules_update(*rules).value()) == *rules);
    }

    return 0;
}

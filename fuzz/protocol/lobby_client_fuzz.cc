// SPDX-License-Identifier: GPL-3.0-or-later
// libFuzzer target for wh::protocol::lobby::Client. The input is a script of
// operations: the connection coming up, host bytes in chunks, well-formed
// host messages picked from a menu (so runs reach the lobby and the screens
// after a round), the clock, the ready button, a team of the player's
// brought and taken back, a round played (with lobby messages kept in the
// game), leaving, a password typed.
// Checks: no crash or sanitizer report; what the client sends tiles into
// whole frames, lobby frames carrying only the client's ten messages at
// their sizes, pongs and wrong-channel notices; an ended client stays
// ended with a reason, but for a started one whose round was played; a
// client in the lobby has its row within 1-12 and teams with colours 0-5
// and 1-8 worms; the map file kept stays within max_map_file, and an
// oversized one is empty.
#include <wh/protocol/framing.hh>
#include <wh/protocol/lobby/client.hh>
#include <wh/protocol/lobby/messages.hh>

#include <support/lobby.hh>

#include <algorithm>
#include <cstdint>
#include <exception>
#include <limits>
#include <optional>
#include <span>
#include <string>
#include <utility>
#include <vector>

namespace lobby = wh::protocol::lobby;
namespace framing = wh::protocol::framing;

namespace {

// A broken invariant ends the run; libFuzzer reports it as a crash.
void require(bool condition) {
    if (!condition) {
        std::terminate();
    }
}

void check_outgoing(std::span<const std::uint8_t> bytes) {
    std::size_t at = 0;
    while (at < bytes.size()) {
        require(bytes.size() - at >= framing::HEADER_SIZE);
        const std::uint8_t channel = bytes[at];
        const std::size_t length = bytes[at + 2] | (std::size_t{bytes[at + 3]} << 8);
        require(length >= framing::HEADER_SIZE && at + length <= bytes.size());

        if (channel == static_cast<std::uint8_t>(framing::Channel::PONG) ||
            channel == static_cast<std::uint8_t>(framing::Channel::WRONG_CHANNEL)) {
            require(length == framing::HEADER_SIZE);
        } else {
            require(channel == static_cast<std::uint8_t>(framing::Channel::LOBBY));
            const auto body = bytes.subspan(at + framing::HEADER_SIZE, length - framing::HEADER_SIZE);
            const auto opcode = lobby::opcode_of(body);
            require(opcode.has_value());
            const std::size_t size = body.size();
            require(
                (opcode == lobby::Opcode::JOIN && size == 124) ||
                (opcode == lobby::Opcode::PLAYER_INFO && size == 110) ||
                (opcode == lobby::Opcode::PASSWORD && size == 20) || (opcode == lobby::Opcode::READY && size == 12) ||
                (opcode == lobby::Opcode::TEAM_ADDED && size == lobby::TEAM_ADDED_SIZE) ||
                (opcode == lobby::Opcode::TEAM_REMOVED && size == 22) ||
                (opcode == lobby::Opcode::RETURNED && size == 8) || (opcode == lobby::Opcode::QUITTING && size == 8) ||
                (opcode == lobby::Opcode::ROUND_WINNER && size == 8) ||
                (opcode == lobby::Opcode::MATCH_WINNER && size == 8) ||
                (opcode == lobby::Opcode::WORMHEAD_ANSWER && size == 2) ||
                (opcode == lobby::Opcode::WORMHEAD_RULES_ANSWER && size == 2));
        }

        at += length;
    }
}

// A team of the player's store, its one-letter name picked by `pick`.
lobby::StoredTeam stored_of(std::uint8_t pick) {
    lobby::StoredTeam team{};
    team[lobby::stored::NAME] = static_cast<std::uint8_t>('a' + (pick % 26));
    return team;
}

lobby::PlayerRow row_of(std::uint8_t pick) {
    lobby::PlayerRow player{};
    player[lobby::row::NICK] = static_cast<std::uint8_t>('A' + (pick % 26));
    const auto blob = lobby::encode_version_info({});
    std::copy_n(blob.begin(), 48, player.begin() + lobby::row::BLOB);
    player[lobby::row::FLAG] = 1;
    player[lobby::row::PRESENT] = 1;
    return player;
}

// Details from here pick a map piece far into its file.
constexpr std::uint8_t FAR_PIECE = 0xF0;

// A well-formed host message, picked by `pick` and shaped by `detail`.
std::vector<std::uint8_t> host_message(std::uint8_t pick, std::uint8_t detail) {
    const auto signed_detail = static_cast<std::int8_t>(detail);
    const std::size_t slot = detail % lobby::TEAM_SLOTS;
    lobby::TeamData team{};
    team[lobby::team::OWNER] = detail % 3 == 0 ? 0 : static_cast<std::uint8_t>(detail % 13);
    team[lobby::team::COLOUR] = static_cast<std::uint8_t>(detail % 6);
    team[lobby::team::NAME] = static_cast<std::uint8_t>('a' + (detail % 26));
    team[lobby::team::WORMS] = static_cast<std::uint8_t>(1 + (detail % 8));
    team[lobby::team::ACTIVE] = 1;
    lobby::PlayerList list{.own_row = 1 + (detail % 12), .rows = {}, .players = 2, .unknown_1 = 0, .teams = 0};
    list.rows[0] = row_of(0);
    list.rows[static_cast<std::size_t>(list.own_row)] = row_of(1);

    switch (pick % 18) {
    case 0:
        return lobby::accepted(detail < 128 ? 500 : 59 + detail);
    case 1:
        return lobby::player_list(list);
    case 2:
        return lobby::team_message({.slot = static_cast<std::int32_t>(slot), .team = team});
    case 3:
        return lobby::scheme_message(signed_detail % 18, detail & 1,
                                     std::vector<std::uint8_t>(219 + (detail % 200), detail));
    case 4:
        return lobby::builtin_scheme(detail % 19);
    case 5:
        return lobby::ready_flag({.ready = detail & 1, .row = detail % 14});
    case 6:
        return lobby::start_game({.seed = detail, .logic_version = signed_detail * 4});
    case 7:
        if (detail >= FAR_PIECE) {
            // A piece far into a file of up to 2 GB, past or at the limit.
            const std::int32_t total = std::numeric_limits<std::int32_t>::max();
            const auto limit = static_cast<std::int32_t>(lobby::MAX_MAP_FILE);
            const std::int32_t offset = (detail & 1) != 0 ? total - 1 : (detail & 2) != 0 ? limit - 1 : 0;
            return lobby::map_chunk(total, offset, std::vector<std::uint8_t>(1, detail));
        }

        return lobby::map_chunk(detail, detail / 2, std::vector<std::uint8_t>(detail / 2));
    case 8:
        return lobby::player_joined({.nick = std::string(1, static_cast<char>('a' + (detail % 26))),
                                     .blob = {},
                                     .flag = 1,
                                     .machine = 0,
                                     .league = {},
                                     .league_byte = 0});
    case 9:
        return lobby::player_left(1 + (detail % 12));
    case 10:
        return lobby::team_added(detail % 13, team);
    case 11:
        return lobby::team_step(static_cast<lobby::Opcode>(22 + (detail % 3)),
                                {.slot = static_cast<std::uint32_t>(slot), .step = signed_detail % 4});
    case 12:
        return lobby::option(lobby::Opcode::TURN_TIME, detail);
    case 13:
        if ((detail & 1) != 0) {
            return lobby::take_back_team(std::string(1, static_cast<char>('a' + (detail % 26))));
        }

        return lobby::chat("GRP:Host:All:hi");
    case 14:
        if (detail % 3 == 1) {
            return lobby::bare(lobby::Opcode::TEAM_REFUSED);
        }

        if (detail % 3 == 2) {
            // A team brought, echoed: the player's own when the row is theirs.
            return lobby::bring_team(1 + (detail % 12), detail % 4, stored_of(detail));
        }

        return lobby::bare(lobby::Opcode::PASSWORD_REQUIRED);
    case 15:
        if (detail % 5 == 0) {
            return lobby::bare(lobby::Opcode::BACK_TO_LOBBY);
        }

        if (detail % 5 == 1) {
            return lobby::word_message(lobby::Opcode::RETURN_CALL, 0);
        }

        if (detail % 5 == 2) {
            lobby::ReturnedRows rows{};
            rows.fill(static_cast<std::uint8_t>(detail & 1));
            return lobby::returned_rows(rows);
        }

        if (detail % 5 == 3) {
            return lobby::word_message(lobby::Opcode::QUIT_TAKEN, 0);
        }

        return lobby::map_file(std::vector<std::uint8_t>(detail));
    case 16: {
        const std::vector<std::uint8_t> rules(1U + detail % 4U, detail);
        if ((detail & 0x80) != 0) {
            return lobby::wormhead_rules_update(rules).value();
        }

        return lobby::wormhead_greeting(rules).value();
    }
    default:
        return lobby::map_file(std::vector<std::uint8_t>(detail));
    }
}

}  // namespace

// libFuzzer calls it; declared first for -Wmissing-prototypes.
extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size);

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size) {
    const std::span<const std::uint8_t> script(data, size);
    if (script.size() < 2) {
        return 0;
    }

    wh::protocol::test::FakeSchemes schemes;
    schemes.valid = (script[0] & 1) != 0;
    std::optional<std::string> password;

    if ((script[0] & 2) != 0) {
        password = "pw";
    }

    // Bits 2 and 3 of the first byte pick the WORMHEAD rules callback: none,
    // refusing, or accepting.
    lobby::JoinOptions options{
        .nick = "Fuzz", .game_id = "1", .password = password, .flag = 1, .version = {}, .seed = script[1]};

    if ((script[0] & 4) != 0) {
        const bool accepts = (script[0] & 8) != 0;
        options.plays_wormhead_rules = [accepts](std::span<const std::uint8_t>) { return accepts; };
    }

    lobby::Client client(std::move(options), schemes, 0);
    lobby::Milliseconds now = 0;
    bool ended = false;

    for (std::size_t at = 2; at < script.size();) {
        const std::uint8_t op = script[at++];
        const std::uint8_t argument = at < script.size() ? script[at++] : 0;
        switch (op % 9) {
        case 0:
            client.connected(now);
            break;
        case 1: {
            const std::size_t count = std::min<std::size_t>(argument, script.size() - at);
            client.received(script.subspan(at, count), now);
            at += count;
            break;
        }
        case 2:
        case 3: {
            const std::uint8_t detail = at < script.size() ? script[at++] : 0;
            client.received(wh::protocol::test::framed(host_message(argument, detail)), now);
            break;
        }
        case 4:
            now += std::int64_t{argument} * 1000;
            client.tick(now);
            break;
        case 5:
            static_cast<void>(client.press_ready());
            break;
        case 6:
            if (argument == 0) {
                client.leave();
            } else if (argument == 1) {
                client.connection_lost();
            } else if (argument % 4 == 2) {
                static_cast<void>(client.bring_team(argument % 5, stored_of(argument)));
            } else if (argument % 4 == 3) {
                static_cast<void>(client.take_back_team((argument / 4) % lobby::TEAM_SLOTS));
            }

            break;
        case 7:
            if (client.end() == lobby::End::STARTED) {
                // The round played: the stream handed over, read in the game,
                // where the lobby messages that arrive are kept (some too
                // large for the lobby's receive), and given back.
                const std::uint8_t detail = at < script.size() ? script[at++] : 0;
                framing::Receiver stream = client.hand_over();

                if ((detail & 1) != 0) {
                    stream.set_channel(framing::Channel::GAME);
                    const auto message = (detail & 2) != 0
                                             ? std::vector<std::uint8_t>(lobby::MAX_MESSAGE_SIZE + detail % 32)
                                             : host_message(detail >> 2, argument);
                    stream.push(wh::protocol::test::framed(message));
                    if (const auto pending = stream.pending_length()) {
                        require(*pending >= framing::HEADER_SIZE);
                    }
                }

                const auto end = static_cast<lobby::RoundEnd>(argument % 3);
                client.round_played(
                    std::move(stream),
                    {.end = end, .winner_alliance = (argument / 3) % 7 - 1, .counted = (argument & 1) != 0}, now);
                ended = client.step() == lobby::Step::ENDED;
                break;
            }

            static_cast<void>(client.teams());
            static_cast<void>(client.download());
            static_cast<void>(client.everyone_back());
            break;
        case 8:
            // Empty, as long as the box takes, or longer.
            client.give_password(std::string(argument % 20, 'p'));
            break;
        default:
            break;
        }

        check_outgoing(client.take_outgoing());
        require(!ended || client.step() == lobby::Step::ENDED);
        ended = client.step() == lobby::Step::ENDED;
        require(ended == (client.end() != lobby::End::NONE));
        require(client.wormhead_rules().empty() || (script[0] & 12) == 12);
        require(client.map().file.size() <= lobby::MAX_MAP_FILE);
        require(!client.map().oversized || client.map().file.empty());

        if (client.step() == lobby::Step::LOBBY || client.step() == lobby::Step::END_SCREEN ||
            client.step() == lobby::Step::MATCH_OVER) {
            require(client.own_row() >= 1 && client.own_row() <= 12);

            for (const auto& team : client.teams()) {
                require(team.data[lobby::team::COLOUR] < 6);
                require(team.data[lobby::team::WORMS] >= 1 && team.data[lobby::team::WORMS] <= 8);
            }
        }
    }

    return 0;
}

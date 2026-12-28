// SPDX-License-Identifier: GPL-3.0-or-later
// libFuzzer target for wh::protocol::lobby::Host. The input is a script of
// operations on the host's six slots: a connection coming in, raw bytes,
// well-formed client messages picked from a menu (so runs reach the lobby),
// a connection lost, the 10 ms pass with some slots' sends still pending,
// the host's ready button and its own changes (teams brought, taken out,
// stepped; players sent away; options, scheme, map, chat; the start), and
// after the start the rounds (streams given back, lobby messages kept in
// the game among them, the round played, the call back, the next round,
// back to the lobby, the host leaving). The
// script's first bytes pick the game: a password, the most players,
// WormNET, the scheme and the map.
// Checks: no crash or sanitizer report; what the host sends a slot tiles
// into whole frames, lobby frames carrying only the host's messages (the
// fixed ones at their sizes) and pongs; the player count is the rows in;
// a slot's row names that slot and is in (until the game ends); a free slot
// has no row; the teams are at most six, owned by rows that are in,
// coloured 0-5; the host's own row is always back; the stage moves only as
// the calls say.
#include <wh/protocol/framing.hh>
#include <wh/protocol/lobby/host.hh>
#include <wh/protocol/lobby/messages.hh>

#include <support/lobby.hh>

#include <algorithm>
#include <array>
#include <cstdint>
#include <exception>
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

// The host's messages, at their sizes when fixed (0 for any).
bool host_message_size(lobby::Opcode opcode, std::size_t size) {
    using lobby::Opcode;

    switch (opcode) {
    case Opcode::PASSWORD_REQUIRED:
    case Opcode::WRONG_PASSWORD:
    case Opcode::NICK_REFUSED:
    case Opcode::GAME_FULL:
    case Opcode::WRONG_GAME_ID:
    case Opcode::WRONG_PROTOCOL:
    case Opcode::TEAM_REFUSED:
    case Opcode::GAME_CLOSED:
        return size == 2;
    case Opcode::BACK_TO_LOBBY:
        return size == 2;
    case Opcode::ACCEPTED:
    case Opcode::BUILTIN_SCHEME:
    case Opcode::PLAYER_LEFT:
    case Opcode::RETURN_CALL:
    case Opcode::QUIT_TAKEN:
    case Opcode::ROUND_TIME:
    case Opcode::TURN_TIME:
    case Opcode::NUMBER_OF_WINS:
    case Opcode::WORM_SELECT:
    case Opcode::WORM_ENERGY:
    case Opcode::WORM_PLACEMENT:
        return size == 8;
    case Opcode::START:
    case Opcode::RETURNED_ROWS:
        return size == 16;
    case Opcode::TEAM_COLOUR:
    case Opcode::TEAM_HANDICAP:
        return size == 12;
    case Opcode::PLAYER_LIST:
        return size == 1572;
    case Opcode::TEAM:
        return size == 3460;
    case Opcode::SCHEME:
        return size >= 304 && size <= 411;
    case Opcode::PLAYER_JOINED:
        return size == 112;
    case Opcode::READY:
    case Opcode::TEAM_WORMS:
        return size == 12;
    case Opcode::TEAM_REMOVED:
        return size == 22;
    case Opcode::TEAM_ADDED:
        return size == lobby::TEAM_ADDED_SIZE;
    case Opcode::MAP:
        return size == 36;
    case Opcode::MAP_FILE:
        return size >= 8;
    case Opcode::MAP_CHUNK:
        return size > 16 && size <= 16 + lobby::MAP_PIECE_SIZE;
    case Opcode::CHAT:
        return size >= 3;
    case Opcode::WORMHEAD_GREETING:
    case Opcode::WORMHEAD_RULES:
        return size > 4;
    default:
        return false;
    }
}

void check_outgoing(std::span<const std::uint8_t> bytes, bool is_wormhead) {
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
            const auto read = lobby::opcode_of(body);
            require(read.has_value());
            const lobby::Opcode opcode = read.value();
            require(host_message_size(opcode, body.size()));
            require(is_wormhead ||
                    (opcode != lobby::Opcode::WORMHEAD_GREETING && opcode != lobby::Opcode::WORMHEAD_RULES));
        }

        at += length;
    }
}

constexpr std::array<const char*, 4> NICKS{"A", "B", "Host", "a:b"};

lobby::TeamData team_of(std::uint8_t detail) {
    lobby::TeamData team{};
    team[lobby::team::NAME] = static_cast<std::uint8_t>('a' + (detail % 8));
    return team;
}

// A well-formed client message, picked by `pick` and shaped by `detail`.
std::vector<std::uint8_t> client_message(std::uint8_t pick, std::uint8_t detail) {
    const std::string nick = NICKS.at(detail % NICKS.size());

    switch (pick % 14) {
    case 0: {
        lobby::JoinBlock block{};
        block[0] = 16000000U + (detail < 128 ? 500U : detail);
        auto message = lobby::join_request(nick, (detail & 4) != 0 ? "" : "extern", block);

        if ((detail & 8) != 0) {
            message.resize(lobby::OLD_JOIN_SIZE);
        }

        return message;
    }
    case 1: {
        lobby::VersionBlob blob = lobby::encode_version_info({});

        if ((detail & 16) != 0) {
            blob = wh::protocol::test::chained_blob(std::vector<std::uint8_t>{2, 0, 0x0A, 0x04});
        }

        return lobby::player_info({.nick = nick,
                                   .blob = blob,
                                   .flag = static_cast<std::uint8_t>(detail % 52),
                                   .league = "",
                                   .league_byte = 0});
    }
    case 2:
        return lobby::password_answer((detail & 1) != 0 ? "pw" : "no");
    case 3:
        return lobby::ready_flag({.ready = detail & 1, .row = detail % 14});
    case 4:
        return lobby::team_added(detail % 8, team_of(detail));
    case 5:
        return lobby::take_back_team(std::string(1, static_cast<char>('a' + (detail % 8))));
    case 6: {
        constexpr std::array<const char*, 5> TYPES{"GLB", "SYS", "PRV", "XYZ", ""};
        const std::string to = (detail & 8) != 0 ? "ALL" : NICKS.at((detail / 16) % NICKS.size());
        return lobby::chat(std::string(TYPES.at(detail % TYPES.size())) + ":" + nick + ":" + to + ":" + nick + " hi");
    }
    case 7:
        return lobby::bare(lobby::Opcode::PING);
    case 8:
        return lobby::bare(lobby::Opcode::CHALLENGE_ANSWER);
    case 9:
        return lobby::word_message(lobby::Opcode::RETURNED, static_cast<std::int8_t>(detail) % 15);
    case 10:
        return lobby::word_message(lobby::Opcode::QUITTING, detail % 14);
    case 11:
        return lobby::word_message(lobby::Opcode::ROUND_WINNER, detail % 6);
    case 12:
        return lobby::bare((detail & 0x80) != 0 ? lobby::Opcode::WORMHEAD_RULES_ANSWER
                                                : lobby::Opcode::WORMHEAD_ANSWER);
    default:
        return std::vector<std::uint8_t>(detail % 4, detail);
    }
}

lobby::HostOptions options_of(std::span<const std::uint8_t, 4> game) {
    lobby::HostOptions options;
    options.nick = "Host";

    if ((game[0] & 1) != 0) {
        options.password = "pw";
    }

    options.wormnet = (game[0] & 2) != 0;
    options.max_players = 2 + (game[0] >> 2) % 6;
    options.team_worms = static_cast<std::int8_t>(game[1]) % 4;

    if ((game[1] & 0x40) != 0) {
        options.wormhead_rules.assign(1 + (game[1] & 7U), game[1]);
    }

    options.scheme.builtin = static_cast<std::int8_t>(game[2]) % 18;
    options.scheme.modified = (game[2] & 0x80) != 0;
    options.scheme.body.fill(game[2]);

    if ((game[3] & 1) != 0) {
        options.map.named = lobby::MapBytes{'M'};
    } else {
        options.map.file.assign(std::size_t{game[3]} * 100, game[3]);
        options.map.oldest_version = static_cast<std::int8_t>(game[3]) * 4;

        if ((game[3] & 2) != 0) {
            options.map.fallback.assign(10, 0xFB);
        }
    }

    return options;
}

lobby::StoredTeam stored_team(std::uint8_t detail) {
    lobby::StoredTeam team{};
    team[lobby::stored::NAME] = static_cast<std::uint8_t>('a' + (detail % 8));
    team[lobby::stored::CPU_LEVEL] = detail >= 240 ? 1 : 0;
    return team;
}

// One of the host's own changes, picked by `pick`, shaped by the next bytes.
void host_change(lobby::Host& host, std::uint8_t pick, std::uint8_t detail, std::uint8_t more) {
    switch (pick % 8) {
    case 0:
        static_cast<void>(host.bring_team(detail, stored_team(detail)));
        break;
    case 1:
        static_cast<void>(host.take_out_team(detail % (lobby::TEAM_SLOTS + 1)));
        break;
    case 2:
        host.kick(detail % (lobby::PLAYER_ROWS + 1));
        break;
    case 3: {
        const std::size_t team = detail % (lobby::TEAM_SLOTS + 1);
        const std::int32_t step = static_cast<std::int8_t>(more) % 4;

        if ((detail & 0x40) != 0) {
            host.step_colour(team, step, (detail & 0x80) != 0);
        } else if ((detail & 0x20) != 0) {
            host.step_handicap(team, step, (detail & 0x80) != 0);
        } else {
            host.step_worms(team, step);
        }

        break;
    }
    case 4:
        static_cast<void>(host.set_option(static_cast<lobby::Opcode>(detail % 32), more,
                                          (more & 1) != 0 ? std::optional<std::int32_t>{more} : std::nullopt));
        break;
    case 5: {
        if ((detail & 0x80) != 0) {
            std::vector<std::uint8_t> rules;

            if ((detail & 0x20) != 0) {
                rules.assign(1 + (more & 7U), more);
            }

            static_cast<void>(host.set_wormhead_rules(std::move(rules)));
            break;
        }

        lobby::HostedScheme scheme{.builtin = static_cast<std::int8_t>(detail) % 18,
                                   .modified = (detail & 0x40) != 0,
                                   .body = {},
                                   .oldest_version = static_cast<std::int8_t>(more) * 4};
        scheme.body.fill(more);
        static_cast<void>(host.set_scheme(scheme));
        break;
    }
    case 6: {
        lobby::HostedMap map;

        if ((detail & 1) != 0) {
            map.named = lobby::MapBytes{'I'};
        } else {
            map.file.assign(std::size_t{more} * 100, detail);
        }

        map.oldest_version = static_cast<std::int8_t>(detail) * 4;
        host.set_map(map);
        break;
    }
    default: {
        const std::string line = std::string("GLB:Host:ALL:") + static_cast<char>('a' + (more % 26));

        if ((detail & 3) == 0) {
            host.say(line);
        } else if ((detail & 3) == 1) {
            host.say_to(more % (lobby::PLAYER_ROWS + 1), line);
        } else if ((detail & 3) == 2) {
            const lobby::StartPlan plan = host.start_plan();
            require(plan.logic_version >= lobby::OLDEST_CLIENT_VERSION && plan.logic_version <= 500);
            const bool was_started = host.started();
            const bool in_lobby = host.stage() == lobby::HostStage::LOBBY;
            const bool started = host.start(more);
            require(started == (in_lobby && plan.can_start()));
            require(host.started() == (was_started || started));
        } else {
            static_cast<void>(host.hand_over(more % lobby::HOST_SLOTS));
        }

        break;
    }
    }
}

// The rounds, picked by `pick`, shaped by the next bytes.
void round_step(lobby::Host& host, std::uint8_t pick, std::uint8_t detail, std::uint8_t more) {
    using lobby::HostStage;
    const HostStage before = host.stage();

    switch (pick % 7) {
    case 0: {
        framing::Receiver stream = host.hand_over(detail % lobby::HOST_SLOTS);

        if ((more & 1) != 0) {
            // In the game the session reads the stream, which keeps the lobby
            // messages that arrive, some too large for the lobby's receive.
            stream.set_channel(framing::Channel::GAME);
            const auto message = (more & 2) != 0 ? std::vector<std::uint8_t>(lobby::MAX_MESSAGE_SIZE + detail % 32)
                                                 : client_message(more >> 2, detail);
            stream.push(wh::protocol::test::framed(message));
            if (const auto pending = stream.pending_length()) {
                require(*pending >= framing::HEADER_SIZE);
            }
        }

        host.take_back(detail % lobby::HOST_SLOTS, std::move(stream));
        break;
    }
    case 1: {
        const auto end = static_cast<lobby::RoundEnd>(detail % 3);
        host.round_played(
            {.end = end, .winner_alliance = static_cast<std::int8_t>(more) % 7, .counted = (more & 0x80) != 0});

        if (before != HostStage::PLAYING) {
            require(host.stage() == before);
        } else if (end == lobby::RoundEnd::UNFINISHED) {
            require(host.stage() == HostStage::ENDED);
        } else {
            require(host.stage() ==
                    (end == lobby::RoundEnd::NEXT_ROUND ? HostStage::END_SCREEN : HostStage::MATCH_OVER));
            require(host.calling_back());
            // The end screen clears every ready flag, after every round.
            require(end != lobby::RoundEnd::NEXT_ROUND ||
                    std::ranges::none_of(host.rows(),
                                         [](const lobby::PlayerRow& row) { return row[lobby::row::READY] != 0; }));
        }

        break;
    }
    case 2: {
        const bool calling = host.calling_back();
        const bool called = host.return_call();
        require(!called || (calling && !host.everyone_back()));
        break;
    }
    case 3: {
        // Shown, with enough allied groups; every present row back and,
        // unless the host is alone, ready.
        require(!host.next_round_shows() || before == HostStage::END_SCREEN);
        const bool can = host.next_round_shows() && host.everyone_back() &&
                         host.start_plan().readiness != lobby::Readiness::CANNOT_START;
        require(host.can_start_next_round() == can);
        require(host.start_next_round(more) == can);
        require(host.stage() == (can ? HostStage::PLAYING : before));
        break;
    }
    case 4: {
        const bool can = host.can_go_back_to_lobby();
        require(!can || before == HostStage::END_SCREEN || before == HostStage::MATCH_OVER);
        require(host.back_to_lobby() == can);
        require(host.stage() == (can ? HostStage::LOBBY : before));
        break;
    }
    case 5:
        host.end_game();
        require(host.stage() ==
                ((before == HostStage::END_SCREEN || before == HostStage::MATCH_OVER) ? HostStage::ENDED : before));
        break;
    default:
        host.say("GLB:Host:ALL:gg");
        break;
    }
}

void check(const lobby::Host& host) {
    require(host.rows()[0][lobby::row::LOADED] == 1);

    if (host.stage() == lobby::HostStage::ENDED) {
        for (std::size_t slot = 0; slot < lobby::HOST_SLOTS; ++slot) {
            require(host.row_of(slot) < 0);
            require(host.step(slot) == lobby::SlotStep::FREE || host.step(slot) == lobby::SlotStep::CLOSED);
        }

        return;
    }

    std::size_t in = 0;

    for (std::size_t row = 0; row < lobby::PLAYER_ROWS; ++row) {
        in += host.rows()[row][lobby::row::PRESENT] != 0 ? 1U : 0U;
    }

    require(host.rows()[0][lobby::row::PRESENT] == 1);
    require(host.player_count() == in);

    // A row named as late with its answer to new rules is a player's that is
    // in, and holds the start.
    const std::vector<std::size_t> late = host.rows_late_with_rules();

    for (const std::size_t row : late) {
        require(row > 0 && row < lobby::PLAYER_ROWS && host.rows()[row][lobby::row::PRESENT] != 0);
    }

    require(late.empty() || !host.start_plan().can_start());
    std::size_t with_rows = 1;

    for (std::size_t slot = 0; slot < lobby::HOST_SLOTS; ++slot) {
        const std::int32_t row = host.row_of(slot);
        require(host.step(slot) != lobby::SlotStep::FREE || row < 0);
        require(host.step(slot) != lobby::SlotStep::GREETED || !host.wormhead_rules().empty());

        if (row >= 0) {
            ++with_rows;
            const lobby::PlayerRow& player = host.rows().at(static_cast<std::size_t>(row));
            require(player[lobby::row::PRESENT] == 1);
            require(player[lobby::row::MACHINE] == slot && player[lobby::row::MACHINE + 1] == 0);
        }
    }

    require(with_rows == in);
    const auto teams = host.teams();
    require(teams.size() == host.team_count() && teams.size() <= lobby::TEAM_SLOTS);

    for (const auto& team : teams) {
        require(team.data[lobby::team::COLOUR] < 6);
        require(host.rows().at(team.data[lobby::team::OWNER])[lobby::row::PRESENT] == 1);
    }
}

}  // namespace

// libFuzzer calls it; declared first for -Wmissing-prototypes.
extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size);

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size) {
    const std::span<const std::uint8_t> script(data, size);
    if (script.size() < 4) {
        return 0;
    }

    const wh::protocol::test::FakeSchemes schemes;
    lobby::Host host(options_of(script.first<4>()), schemes);
    const bool is_wormhead = !host.wormhead_rules().empty();

    lobby::Milliseconds now = 0;
    for (std::size_t at = 4; at < script.size();) {
        const std::uint8_t op = script[at++];
        const std::uint8_t argument = at < script.size() ? script[at++] : 0;
        const std::size_t slot = argument % lobby::HOST_SLOTS;
        now += argument;
        host.tick(now);
        switch (op % 10) {
        case 0:
            static_cast<void>(host.accept(0x0100007FU + argument));
            break;
        case 1: {
            const std::size_t count = std::min<std::size_t>(argument, script.size() - at);
            host.received(slot, script.subspan(at, count));
            at += count;
            break;
        }
        case 2:
        case 3: {
            const std::uint8_t pick = at < script.size() ? script[at++] : 0;
            const std::uint8_t detail = at < script.size() ? script[at++] : 0;
            host.received(slot, wh::protocol::test::framed(client_message(pick, detail)));
            break;
        }
        case 4:
            host.connection_lost(slot);
            break;
        case 5: {
            std::array<std::size_t, lobby::HOST_SLOTS> unsent{};

            for (std::size_t each = 0; each < lobby::HOST_SLOTS; ++each) {
                unsent.at(each) = (argument >> each) & 1U;
            }

            host.pass(unsent);
            break;
        }
        case 6: {
            // In the lobby, and on the end screen while it shows once everyone
            // is back.
            const bool can = host.can_press_ready();
            require(!can || host.stage() == lobby::HostStage::LOBBY ||
                    (host.next_round_shows() && host.everyone_back()));
            const std::uint8_t ready = host.rows()[0][lobby::row::READY];
            host.press_ready();
            require((host.rows()[0][lobby::row::READY] != ready) == can);
            break;
        }
        case 7: {
            const std::uint8_t pick = at < script.size() ? script[at++] : 0;
            const std::uint8_t more = at < script.size() ? script[at++] : 0;
            host_change(host, pick, argument, more);
            break;
        }
        case 8: {
            const std::uint8_t pick = at < script.size() ? script[at++] : 0;
            const std::uint8_t more = at < script.size() ? script[at++] : 0;
            round_step(host, pick, argument, more);
            break;
        }
        default:
            static_cast<void>(host.chat());
            static_cast<void>(host.map_pending(slot));
            static_cast<void>(host.version_of(slot));
            break;
        }

        for (std::size_t each = 0; each < lobby::HOST_SLOTS; ++each) {
            check_outgoing(host.take_outgoing(each), is_wormhead);
        }

        require(host.wormhead_rules().empty() == !is_wormhead);
        check(host);
    }

    return 0;
}

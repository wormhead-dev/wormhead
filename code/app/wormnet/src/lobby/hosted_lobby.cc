// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/wormnet/lobby/hosted_lobby.hh>

#include <lobby/hosted_round.hh>
#include <lobby/lobby_view.hh>
#include <wire_text.hh>

#include <wh/match_setup/wormhead_rules.hh>
#include <wh/network/endpoint.hh>
#include <wh/protocol/lobby/chat_box.hh>

#include <algorithm>
#include <array>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <limits>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <tuple>
#include <utility>
#include <vector>

namespace wh::wormnet {

namespace {

namespace lobby = protocol::lobby;

// How often WA.exe's lobby runs its pass, in milliseconds.
constexpr std::int64_t PASS_INTERVAL = 10;
// Timer 4 calls the players back from the round every 2 s.
constexpr std::int64_t CALL_BACK_INTERVAL = 2000;

// The lists show the game as one that asks for a password when its lobby
// has one. The lobby asks it as WA.exe's players send it, in the wire's
// code page.
HostedLobbyOptions with_password(HostedLobbyOptions&& options) {
    options.game.password = options.lobby.password.has_value();
    if (options.lobby.password) {
        options.lobby.password = wire_from_utf8(*options.lobby.password);
    }

    return std::move(options);
}

// An address as WA.exe's lobby is given it: its four numbers in the order
// the socket holds them, read as a little-endian number, so 127.0.0.1 is
// 0x0100007F.
std::uint32_t socket_order(std::uint32_t address) { return std::byteswap(address); }

// The host's nick, as its row shows it to the players.
std::string host_nick(const lobby::Host& host) { return lobby::row_text(host.rows().front(), lobby::row::NICK); }

// The team in slot `slot`, none for a free one.
std::optional<lobby::TeamData> team_in_slot(const lobby::Host& host, std::size_t slot) {
    const std::vector<lobby::LobbyTeam> teams = host.teams();
    const auto team = std::ranges::find(teams, slot, &lobby::LobbyTeam::slot);
    return team == teams.end() ? std::nullopt : std::optional(team->data);
}

// Whether `step` changed the team in slot `slot`: WA.exe's buttons do
// nothing past an end, and the host's lobby says nothing of it.
bool changes_team(lobby::Host& host, std::size_t slot, const std::function<void(lobby::Host&)>& step) {
    const std::optional<lobby::TeamData> before = team_in_slot(host, slot);
    step(host);
    return before.has_value() && team_in_slot(host, slot) != before;
}

// The players with more than one team where each plays one, in the lobby's
// order: a round of simultaneous turns records a player's first team alone
// (docs/design/recording-stage.md).
std::vector<std::string> players_with_several_teams(const lobby::Host& host) {
    if (!match_setup::asks_simultaneous_turns(host.wormhead_rules())) {
        return {};
    }

    std::array<std::size_t, lobby::PLAYER_ROWS> teams{};
    for (const lobby::LobbyTeam& team : host.teams()) {
        // A team's owner is a row that is in, as lobby_teams has it.
        if (const std::size_t owner = team.data[lobby::team::OWNER]; owner < teams.size()) {
            ++teams.at(owner);
        }
    }

    std::vector<std::string> players;
    for (std::size_t row = 0; row < teams.size(); ++row) {
        if (teams.at(row) > 1) {
            players.push_back(utf8_from_wire(lobby::row_text(host.rows().at(row), lobby::row::NICK)));
        }
    }

    return players;
}

}  // namespace

HostedLobby::HostedLobby(HostedLobbyOptions&& options, const lobby::SchemeSource& schemes, std::int64_t now)
    : schemes_(&schemes)
    , options_(with_password(std::move(options)))
    , game_(options_.game, now)
    , round_(std::make_unique<HostedRound>()) {}

HostedLobby::~HostedLobby() = default;

void HostedLobby::update(std::int64_t now) {
    game_.update(now);
    if (!lobby_ && game_.status() == HostedStatus::OPEN) {
        open_lobby();
    }

    if (lobby_) {
        lobby::Host& host = *lobby_;
        take_players(host);
        if (round_->round() != nullptr) {
            for (const std::size_t slot : round_->carry(players_)) {
                lose_player(host, slot);
            }
        } else {
            host.tick(now);
            read_players(host);
            call_back(host, now);
            // What the lobby holds for a slot goes before the pass, which
            // drops what a closed slot still holds.
            send_outgoing(host);
            pass(host, now);
            let_closed_go(host);
            if (host.started()) {
                round_->look(host, players_, options_.game.wormnet.has_value(), now);
            }
        }
    }

    follow_leaving();
}

void HostedLobby::close() {
    round_->reset();
    played_ = {};
    lobby_.reset();
    for (std::optional<network::TcpStream>& player : players_) {
        player.reset();
    }
    leaving_.clear();
    game_.close();
}

std::vector<LobbyPlayer> HostedLobby::players() const {
    if (!lobby_) {
        return {};
    }

    const lobby::HostStage stage = lobby_->stage();
    const std::vector<std::size_t> lost = lobby_->lost_rows();
    const std::vector<std::size_t> left = lobby_->left_rows();
    return lobby_players(lobby_->rows(), stage == lobby::HostStage::END_SCREEN || stage == lobby::HostStage::MATCH_OVER,
                         {.lost = lost, .left = left});
}

std::vector<std::string> HostedLobby::too_old_to_go_back() const {
    std::vector<std::string> nicks;
    if (!lobby_ || lobby_->stage() != lobby::HostStage::END_SCREEN) {
        return nicks;
    }

    for (const std::size_t row : lobby_->rows_too_old_to_go_back()) {
        nicks.push_back(utf8_from_wire(lobby::row_text(lobby_->rows().at(row), lobby::row::NICK)));
    }

    return nicks;
}

std::vector<LobbyTeamRow> HostedLobby::teams() const {
    return lobby_ ? lobby_teams(lobby_->teams(), lobby_->rows()) : std::vector<LobbyTeamRow>();
}

std::vector<LobbyChatLine> HostedLobby::chat() const {
    return lobby_ ? lobby_chat(lobby_->chat(), host_nick(*lobby_)) : std::vector<LobbyChatLine>();
}

std::vector<LobbyRefusal> HostedLobby::take_refused() {
    std::vector<LobbyRefusal> refusals;
    if (!lobby_) {
        return refusals;
    }

    for (const lobby::RefusedPlayer& player : lobby_->take_refused()) {
        // The lobby holds the address in the socket's order: swapped back.
        refusals.push_back({.nick = utf8_from_wire(player.nick),
                            .address = network::address_text(socket_order(player.address)),
                            .refusal = player.refusal});
    }

    return refusals;
}

const lobby::HostedScheme& HostedLobby::scheme() const { return lobby_ ? lobby_->scheme() : options_.lobby.scheme; }

std::string HostedLobby::map_name() const {
    const lobby::HostedMap& map = lobby_ ? lobby_->map() : options_.lobby.map;
    return map.named ? utf8_from_wire(lobby::map_text(*map.named)) : std::string();
}

bool HostedLobby::set_wormhead_rules(std::vector<std::uint8_t> rules) {
    return lobby_ && lobby_->set_wormhead_rules(std::move(rules));
}

void HostedLobby::say(std::string_view text) {
    if (!lobby_) {
        return;
    }

    const std::string typed = wire_from_utf8(text);
    const std::string_view taken = std::string_view(typed).substr(0, lobby::CHAT_BOX_LENGTH);
    if (const std::optional<std::string> line = lobby::chat_box_line(taken, host_nick(*lobby_))) {
        lobby_->say(*line);
    }
}

std::optional<std::size_t> HostedLobby::bring_team(std::size_t place, const lobby::StoredTeam& team) {
    if (!lobby_ || place > std::numeric_limits<std::uint8_t>::max()) {
        return std::nullopt;
    }

    const std::vector<lobby::LobbyTeam> before = lobby_->teams();
    if (!lobby_->bring_team(static_cast<std::uint8_t>(place), team)) {
        return std::nullopt;
    }

    // It took the first free slot, and the teams are listed by their slots:
    // as many are before it as there were in the slots before that one.
    std::size_t taken = 0;
    while (taken < before.size() && before[taken].slot == taken) {
        ++taken;
    }

    return taken;
}

bool HostedLobby::step_colour(std::size_t slot, std::int32_t step) {
    return lobby_ && changes_team(*lobby_, slot, [&](lobby::Host& host) { host.step_colour(slot, step, true); });
}

bool HostedLobby::step_worms(std::size_t slot, std::int32_t step) {
    return lobby_ && changes_team(*lobby_, slot, [&](lobby::Host& host) { host.step_worms(slot, step); });
}

bool HostedLobby::step_handicap(std::size_t slot, std::int32_t step) {
    return lobby_ && changes_team(*lobby_, slot, [&](lobby::Host& host) { host.step_handicap(slot, step, true); });
}

bool HostedLobby::take_out_team(std::size_t slot) { return lobby_ && lobby_->take_out_team(slot); }

bool HostedLobby::kick(std::string_view nick) {
    if (!lobby_ || lobby_->stage() != lobby::HostStage::LOBBY) {
        return false;
    }

    // Past the host's own row, which no player sends away.
    const auto& rows = lobby_->rows();
    for (std::size_t row = 1; row < rows.size(); ++row) {
        if (rows[row][lobby::row::PRESENT] != 0 &&
            utf8_from_wire(lobby::row_text(rows[row], lobby::row::NICK)) == nick) {
            lobby_->kick(row);
            return true;
        }
    }

    return false;
}

bool HostedLobby::press_ready() {
    if (!lobby_) {
        return false;
    }

    const std::uint8_t before = lobby_->rows().front()[lobby::row::READY];
    lobby_->press_ready();
    return lobby_->rows().front()[lobby::row::READY] != before;
}

LobbyStart HostedLobby::start_state() const {
    if (!lobby_ || lobby_->stage() != lobby::HostStage::LOBBY) {
        return {};
    }

    const lobby::StartPlan plan = lobby_->start_plan();
    LobbyStart start{.teams = lobby_->team_count() != 0,
                     .ready = plan.readiness != lobby::Readiness::CANNOT_START,
                     .unplayable = {},
                     .version_conflict = plan.version_conflict,
                     .several_teams = players_with_several_teams(*lobby_),
                     .startable = false};
    start.startable = plan.can_start() && start.several_teams.empty();
    for (const lobby::BlockedRow& blocked : plan.blocked) {
        start.unplayable.push_back(
            {.nick = utf8_from_wire(lobby::row_text(lobby_->rows().at(blocked.row), lobby::row::NICK)),
             .map = blocked.map,
             .scheme = blocked.scheme});
    }

    return start;
}

bool HostedLobby::start(std::uint32_t seed) {
    // The seed goes as WA.exe keeps it, a dword read as signed.
    if (!lobby_ || !start_state().startable || !lobby_->start(std::bit_cast<std::int32_t>(seed))) {
        return false;
    }

    game_.start();
    round_->start(seed);
    return true;
}

const LobbyRound* HostedLobby::round() const { return round_->round(); }

void HostedLobby::round_played(const lobby::RoundOver& over, std::uint32_t rolling_seed, std::int64_t now) {
    if (round_->round() == nullptr || !lobby_) {
        return;
    }

    lobby::Host& host = *lobby_;
    round_->played(host, players_, rolling_seed);
    host.round_played(over);
    if (over.end != lobby::RoundEnd::UNFINISHED) {
        played_ = {.count = played_.count + 1, .last = over};
    }

    next_call_ = now + CALL_BACK_INTERVAL;
    send_outgoing(host);
    let_closed_go(host);
}

bool HostedLobby::start_next_round() {
    if (!lobby_ || !lobby_->start_next_round(std::bit_cast<std::int32_t>(round_->rolling_seed()))) {
        return false;
    }

    round_->start_next(played_.count);
    return true;
}

bool HostedLobby::back_to_lobby() {
    if (!lobby_ || !lobby_->back_to_lobby()) {
        return false;
    }

    played_ = {};
    return true;
}

void HostedLobby::open_lobby() {
    options_.lobby.nick = game_.nick();
    options_.lobby.game_id = std::string(game_.game_id());
    options_.lobby.wormnet = options_.game.wormnet.has_value();
    // A copy: the scheme and the map it opens on stay the lobby's after.
    lobby_.emplace(options_.lobby, *schemes_);
}

void HostedLobby::take_players(lobby::Host& host) {
    // A player the lobby has no slot for is let go at once, as WA.exe's
    // listener refuses one.
    for (std::optional<HostedPlayer> player = game_.take_player(); player.has_value(); player = game_.take_player()) {
        if (const std::optional<std::size_t> slot = host.accept(socket_order(player->address))) {
            players_.at(*slot) = std::move(player->connection);
        }
    }
}

void HostedLobby::read_players(lobby::Host& host) {
    for (std::size_t slot = 0; slot < players_.size(); ++slot) {
        std::optional<network::TcpStream>& player = players_.at(slot);
        if (!player) {
            continue;
        }

        const network::StreamState state = player->update();
        const std::vector<std::uint8_t> bytes = player->take_received();
        if (host.started()) {
            // While timer 3 looks, what comes is the round's.
            round_->came_early(slot, bytes);
        } else if (!bytes.empty()) {
            host.received(slot, bytes);
        }

        if (state == network::StreamState::CLOSED || state == network::StreamState::FAILED) {
            lose_player(host, slot);
        }
    }
}

void HostedLobby::send_outgoing(lobby::Host& host) {
    for (std::size_t slot = 0; slot < players_.size(); ++slot) {
        const std::vector<std::uint8_t> bytes = host.take_outgoing(slot);
        if (std::optional<network::TcpStream>& player = players_.at(slot); player && !bytes.empty()) {
            player->send(bytes);
            // To the system at once, as WA.exe sends: what it does not take
            // yet is what the pass counts as the connection's.
            player->update();
        }
    }
}

void HostedLobby::pass(lobby::Host& host, std::int64_t now) {
    if (now < next_pass_) {
        return;
    }

    next_pass_ = now + PASS_INTERVAL;
    std::array<std::size_t, lobby::HOST_SLOTS> unsent{};
    for (std::size_t slot = 0; slot < players_.size(); ++slot) {
        if (const std::optional<network::TcpStream>& player = players_.at(slot)) {
            unsent.at(slot) = player->unsent();
        }
    }
    host.pass(unsent);
    // The pieces of a map file, and the word that a player left.
    send_outgoing(host);
}

void HostedLobby::call_back(lobby::Host& host, std::int64_t now) {
    if (host.calling_back() && now >= next_call_) {
        next_call_ = now + CALL_BACK_INTERVAL;
        std::ignore = host.return_call();
    }
}

// A slot the lobby closed is free again once a pass took its player out,
// which may be the pass of the same update.
void HostedLobby::let_closed_go(lobby::Host& host) {
    for (std::size_t slot = 0; slot < players_.size(); ++slot) {
        std::optional<network::TcpStream>& player = players_.at(slot);
        const lobby::SlotStep step = host.step(slot);
        if (player && (step == lobby::SlotStep::CLOSED || step == lobby::SlotStep::FREE)) {
            player->close();
            leaving_.push_back(std::move(player).value());
            player.reset();
        }
    }
}

void HostedLobby::follow_leaving() {
    for (network::TcpStream& leaving : leaving_) {
        leaving.update();
        // What a player says as it goes is for nobody.
        std::ignore = leaving.take_received();
    }
    std::erase_if(leaving_, [](const network::TcpStream& leaving) {
        return leaving.state() == network::StreamState::CLOSED || leaving.state() == network::StreamState::FAILED;
    });
}

// A player whose connection broke: the lobby's next pass takes it out, or
// between rounds counts it back at once and lets it go once everyone is.
void HostedLobby::lose_player(lobby::Host& host, std::size_t slot) {
    host.connection_lost(slot);
    players_.at(slot).reset();
}

}  // namespace wh::wormnet

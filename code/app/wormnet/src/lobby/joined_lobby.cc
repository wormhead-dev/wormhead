// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/wormnet/lobby/joined_lobby.hh>

#include <lobby/lobby_view.hh>
#include <lobby/round_choices.hh>
#include <lobby/round_link.hh>
#include <wire_text.hh>

#include <wh/protocol/lan/discovery.hh>
#include <wh/protocol/lobby/chat_box.hh>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace wh::wormnet {

namespace {

namespace lobby = protocol::lobby;

// The join as the host reads it: its texts in the wire's code page.
JoinedLobbyOptions on_wire(JoinedLobbyOptions&& options) {
    options.join.nick = wire_from_utf8(options.join.nick);
    if (options.join.password) {
        options.join.password = wire_from_utf8(*options.join.password);
    }

    return std::move(options);
}

}  // namespace

JoinedLobby::JoinedLobby(JoinedLobbyOptions&& options, const lobby::SchemeSource& schemes, std::int64_t now)
    : options_(on_wire(std::move(options)))
    , connection_(std::string(options_.address), options_.port)
    , client_(options_.join, schemes, now) {}

JoinedLobby::~JoinedLobby() = default;

void JoinedLobby::update(std::int64_t now) {
    // A ready pressed since the last frame may have put the player in the
    // round the host started.
    hand_over_round();

    if (round_) {
        // The round's bytes, both ways: the lobby takes none until it is
        // played. Check drop/abort before updating the socket.
        if (link_->carry(connection_)) {
            lost_ = true;
        }

        return;
    }

    const network::StreamState state = connection_.update();
    if (state == network::StreamState::OPEN && !connected_) {
        connected_ = true;
        client_.connected(now);
    }

    const bool ended = state == network::StreamState::CLOSED || state == network::StreamState::FAILED;

    if (const std::vector<std::uint8_t> bytes = connection_.take_received(); !bytes.empty()) {
        client_.received(bytes, now);
    }

    // The host went back to the lobby: the match starts again from its
    // first round.
    if (client_.step() == lobby::Step::LOBBY) {
        played_ = {};
    }

    if (ended && !lost_) {
        lost_ = true;
        if (connected_) {
            client_.connection_lost();
        } else {
            client_.connect_failed();
        }
    }

    client_.tick(now);
    if (const std::vector<std::uint8_t> bytes = client_.take_outgoing(); !bytes.empty()) {
        connection_.send(bytes);
    }

    hand_over_round();
    // A join that ended has nothing more to say: what it holds goes out
    // first.
    if (client_.step() == lobby::Step::ENDED && client_.end() != lobby::End::STARTED && !closing_) {
        closing_ = true;
        connection_.close();
    }
}

void JoinedLobby::round_played(const lobby::RoundOver& over, std::int64_t now) {
    if (!round_) {
        return;
    }

    round_.reset();
    client_.round_played(link_->take_back(connection_), over, now);
    link_.reset();
    if (over.end != lobby::RoundEnd::UNFINISHED) {
        played_ = {.count = played_.count + 1, .last = over};
    }

    // A connection lost during the round is the lobby's to know now.
    if (lost_) {
        client_.connection_lost();
    }

    if (const std::vector<std::uint8_t> bytes = client_.take_outgoing(); !bytes.empty()) {
        connection_.send(bytes);
    }

    if (client_.step() == lobby::Step::ENDED && !closing_) {
        closing_ = true;
        connection_.close();
    }
}

void JoinedLobby::hand_over_round() {
    if (round_ || client_.end() != lobby::End::STARTED) {
        return;
    }

    link_ = std::make_unique<RoundLink>(client_.hand_over());
    round_ = LobbyRound{
        .choices = joined_choices(client_, options_.join.nick, options_.join.game_id != protocol::lan::GAME_ID),
        .links = {&link_->link()},
        .next_round = client_.next_round(),
        .rounds_before = played_.count};
}

void JoinedLobby::leave() { client_.leave(); }

void JoinedLobby::give_password(std::string_view text) { client_.give_password(wire_from_utf8(text)); }

bool JoinedLobby::bring_team(std::size_t place, const lobby::StoredTeam& team) {
    if (place > std::numeric_limits<std::uint8_t>::max()) {
        return false;
    }

    return client_.bring_team(static_cast<std::uint8_t>(place), team);
}

bool JoinedLobby::take_back_team(std::size_t slot) { return client_.take_back_team(slot); }

bool JoinedLobby::say(std::string_view text) {
    const std::string typed = wire_from_utf8(text);
    const std::string_view taken = std::string_view(typed).substr(0, lobby::CHAT_BOX_LENGTH);
    if (lobby::away_command(taken)) {
        client_.go_away();
        return client_.away();
    }

    if (const std::optional<std::string> line = lobby::chat_box_line(taken, options_.join.nick)) {
        client_.say(*line);
    }

    return false;
}

bool JoinedLobby::gone() const {
    return connection_.state() == network::StreamState::CLOSED || connection_.state() == network::StreamState::FAILED;
}

std::vector<LobbyPlayer> JoinedLobby::players() const {
    const lobby::Step step = client_.step();
    return lobby_players(client_.rows(), step == lobby::Step::END_SCREEN || step == lobby::Step::MATCH_OVER);
}

std::vector<LobbyTeamRow> JoinedLobby::teams() const { return lobby_teams(client_.teams(), client_.rows()); }

std::vector<LobbyChatLine> JoinedLobby::chat() const { return lobby_chat(client_.chat(), options_.join.nick); }

std::optional<lobby::HostedScheme> JoinedLobby::scheme() const {
    if (!client_.admitted()) {
        return std::nullopt;
    }

    return lobby::HostedScheme{
        .builtin = client_.scheme_builtin(), .modified = client_.scheme_modified(), .body = client_.scheme()};
}

std::string JoinedLobby::map_name() const { return utf8_from_wire(client_.map().name); }

}  // namespace wh::wormnet

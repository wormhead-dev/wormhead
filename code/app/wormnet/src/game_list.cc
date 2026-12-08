// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/wormnet/game_list.hh>

#include <lan_games.hh>
#include <server/server_games.hh>
#include <wire_text.hh>

#include <wh/network/endpoint.hh>
#include <wh/protocol/wormnet/irc.hh>

#include <algorithm>
#include <cstdint>
#include <functional>
#include <utility>

namespace wh::wormnet {

namespace {

// A GAME row's joinable field for a game WA.exe joins.
constexpr std::int32_t JOINABLE = 1;

protocol::wormnet::BrowseOptions browse_options(const GameListOptions& options) {
    protocol::wormnet::BrowseOptions browse;
    browse.host = options.host;
    browse.port = options.port;
    browse.nick = protocol::wormnet::irc::nick_from(options.name);
    return browse;
}

ListStatus status_of(protocol::wormnet::BrowseError error) {
    switch (error) {
    case protocol::wormnet::BrowseError::NONE:
        return ListStatus::UP;
    case protocol::wormnet::BrowseError::SERVER_REFUSED:
        return ListStatus::REFUSED;
    case protocol::wormnet::BrowseError::NICK_REFUSED:
        return ListStatus::NAME_REFUSED;
    case protocol::wormnet::BrowseError::BANNED:
        return ListStatus::BANNED;
    case protocol::wormnet::BrowseError::SERVER_UNREACHABLE:
    case protocol::wormnet::BrowseError::NO_IRC_SERVER:
    case protocol::wormnet::BrowseError::IRC_UNREACHABLE:
    case protocol::wormnet::BrowseError::IRC_CLOSED:
    case protocol::wormnet::BrowseError::TIMED_OUT:
        break;
    }
    return ListStatus::UNREACHABLE;
}

ListedGame listed(const protocol::wormnet::irc::ListedChannel& channel, const protocol::wormnet::page::GameRow& game) {
    return {.name = utf8_from_wire(game.name),
            .host = utf8_from_wire(game.host),
            .channel = utf8_from_wire(channel.name),
            .topic = utf8_from_wire(channel.topic),
            .country = utf8_from_wire(game.country().value_or("")),
            .password = game.password != 0,
            .local_network = false,
            .address = game.address_host(),
            .port = game.address_port(),
            .id = game.id};
}

ListedGame listed(const LanGames::Found& found) {
    return {.name = utf8_from_wire(found.game.name),
            .host = utf8_from_wire(found.game.host),
            .channel = {},
            .topic = {},
            .country = {},
            .password = found.game.password,
            .local_network = true,
            .address = network::address_text(found.host.address),
            .port = found.host.port,
            .id = 0};
}

}  // namespace

GameList::GameList(const GameListOptions& options)
    : server_(std::make_unique<ServerGames>(browse_options(options)))
    , lan_(options.local_query ? std::make_unique<LanGames>(*options.local_query) : nullptr) {}

GameList::~GameList() = default;

void GameList::update(std::int64_t now) {
    if (!started_) {
        started_ = true;
        refresh(now);
    }
    server_->update(now);
    const bool local_changed = lan_ && lan_->update(now);

    const bool read_ended = server_->take_read_ended();
    if (read_ended) {
        end_read();
    }
    if (read_ended || local_changed) {
        list();
    }
}

void GameList::refresh(std::int64_t now) {
    started_ = true;
    server_->refresh(now);
}

ListStatus GameList::status() const { return read_once_ ? status_of(error_) : ListStatus::CONNECTING; }

bool GameList::reading() const { return server_->browser().busy(); }

std::int64_t GameList::read_at() const { return server_->browser().updated(); }

std::int64_t GameList::next_read() const { return server_->browser().next_round(); }

void GameList::end_read() {
    const protocol::wormnet::Browser& browser = server_->browser();
    read_once_ = true;
    error_ = browser.error();
    server_message_ = utf8_from_wire(browser.server_message());

    // A read that failed leaves no games, so nobody joins one that is gone.
    rooms_.clear();
    if (error_ != protocol::wormnet::BrowseError::NONE) {
        return;
    }
    for (const protocol::wormnet::ChannelGames& channel : browser.channels()) {
        ListedRoom& room = rooms_.emplace_back(ListedRoom{.name = utf8_from_wire(channel.channel.name),
                                                          .topic = utf8_from_wire(channel.channel.topic),
                                                          .players = channel.channel.users,
                                                          .games = {},
                                                          .read = channel.games_read});
        // WA.exe joins a listed game only when its row's joinable field is
        // 1; any other value most likely marks a game that started. Such a
        // row is left out, as a started game on the local network is.
        for (const protocol::wormnet::page::GameRow& game : channel.games) {
            if (game.joinable == JOINABLE) {
                room.games.push_back(listed(channel.channel, game));
            }
        }
        // WormNET counts its ids up: the highest is the newest game.
        std::ranges::stable_sort(room.games, std::greater{}, &ListedGame::id);
    }
}

void GameList::list() {
    games_.clear();
    if (lan_) {
        for (const LanGames::Found& found : lan_->games()) {
            games_.push_back(listed(found));
        }
    }
    local_count_ = games_.size();

    for (const ListedRoom& room : rooms_) {
        games_.insert(games_.end(), room.games.begin(), room.games.end());
    }
}

}  // namespace wh::wormnet

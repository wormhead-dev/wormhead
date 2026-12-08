// SPDX-License-Identifier: GPL-3.0-or-later
#include <server/server_games.hh>

#include <wire_text.hh>

#include <string>
#include <utility>
#include <variant>
#include <vector>

namespace wh::wormnet {

namespace {

bool ended(network::StreamState state) {
    return state == network::StreamState::CLOSED || state == network::StreamState::FAILED;
}

}  // namespace

ServerGames::ServerGames(protocol::wormnet::BrowseOptions&& options) : browser_(std::move(options)) {}

void ServerGames::update(std::int64_t now) {
    browser_.tick(now);
    follow_read();
    carry_out(now);
    move_request(now);
    move_chat(now);
    move_leaving();
}

void ServerGames::refresh(std::int64_t now) {
    browser_.refresh(now);
    follow_read();
    carry_out(now);
}

bool ServerGames::take_read_ended() { return std::exchange(read_ended_, false); }

void ServerGames::follow_read() {
    const bool reading = browser_.busy();
    read_ended_ = read_ended_ || (reading_ && !reading);
    reading_ = reading;
}

void ServerGames::carry_out(std::int64_t now) {
    for (const protocol::wormnet::BrowseRequest& asked : browser_.take_requests()) {
        if (const auto* get = std::get_if<protocol::wormnet::HttpGet>(&asked)) {
            request_.emplace(*get, now);
        } else if (const auto* connect = std::get_if<protocol::wormnet::IrcConnect>(&asked)) {
            chat_.emplace(std::string(connect->host), connect->port);
            chat_open_ = false;
        } else if (const auto* send = std::get_if<protocol::wormnet::IrcSend>(&asked)) {
            if (chat_) {
                chat_->send(bytes_of(send->bytes));
            }
        } else if (chat_) {
            // An open connection sends its last line before it closes; one
            // still being made is dropped.
            if (chat_open_) {
                chat_->close();
                leaving_.push_back(std::move(chat_).value());
            }
            chat_.reset();
            chat_open_ = false;
        }
    }
}

void ServerGames::move_request(std::int64_t now) {
    if (!request_) {
        return;
    }
    const FetchState state = request_->update(now);
    if (state == FetchState::RUNNING) {
        return;
    }
    // The browser may ask for its next page as it is told of this one.
    const std::vector<std::uint8_t> answer = request_->answer();
    request_.reset();
    if (state == FetchState::ANSWERED) {
        browser_.http_answered(answer, now);
    } else {
        browser_.http_failed(now);
    }
    follow_read();
    carry_out(now);
}

void ServerGames::move_chat(std::int64_t now) {
    if (!chat_) {
        return;
    }
    const network::StreamState state = chat_->update();
    const std::vector<std::uint8_t> arrived = chat_->take_received();

    if (!chat_open_ && (state == network::StreamState::OPEN || !arrived.empty())) {
        chat_open_ = true;
        browser_.irc_connected();
        follow_read();
        carry_out(now);
    }
    if (chat_ && !arrived.empty()) {
        browser_.irc_received(arrived, now);
        follow_read();
        carry_out(now);
    }
    // Still there, so the browser did not ask for its end.
    if (chat_ && ended(state)) {
        chat_.reset();
        chat_open_ = false;
        browser_.irc_failed(now);
        follow_read();
        carry_out(now);
    }
}

void ServerGames::move_leaving() {
    std::erase_if(leaving_, [](network::TcpStream& stream) { return ended(stream.update()); });
}

}  // namespace wh::wormnet

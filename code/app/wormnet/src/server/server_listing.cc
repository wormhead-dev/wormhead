// SPDX-License-Identifier: GPL-3.0-or-later
#include <server/server_listing.hh>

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

ServerListing::ServerListing(protocol::wormnet::ListingOptions&& options, std::int64_t now)
    : listing_(std::move(options)) {
    listing_.start(now);
    carry_out();
}

void ServerListing::update(std::int64_t now) {
    listing_.tick(now);
    carry_out();
    move_request(now);
    move_chat(now);
    move_leaving();
    if (!request_ && !waiting_.empty()) {
        request_.emplace(waiting_.front(), now);
        waiting_.pop_front();
    }
}

void ServerListing::close_game() {
    listing_.close_game();
    carry_out();
}

void ServerListing::leave() {
    listing_.leave();
    carry_out();
}

void ServerListing::carry_out() {
    for (const protocol::wormnet::BrowseRequest& asked : listing_.take_requests()) {
        if (const auto* get = std::get_if<protocol::wormnet::HttpGet>(&asked)) {
            waiting_.push_back(*get);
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

void ServerListing::move_request(std::int64_t now) {
    if (!request_) {
        return;
    }
    const FetchState state = request_->update(now);
    if (state == FetchState::RUNNING) {
        return;
    }
    const std::vector<std::uint8_t> answer = request_->answer();
    const std::string local = request_->local_address();
    request_.reset();
    if (state == FetchState::ANSWERED) {
        // The address this machine asked from is the game's if it has none,
        // as WA.exe's HTTP connection fills it; through the proxy the game
        // has the proxy's.
        listing_.http_answered(answer, local, now);
    } else {
        listing_.http_failed(now);
    }
    carry_out();
}

void ServerListing::move_chat(std::int64_t now) {
    if (!chat_) {
        return;
    }
    const network::StreamState state = chat_->update();
    const std::vector<std::uint8_t> arrived = chat_->take_received();

    if (!chat_open_ && (state == network::StreamState::OPEN || !arrived.empty())) {
        chat_open_ = true;
        listing_.irc_connected();
        carry_out();
    }
    if (chat_ && !arrived.empty()) {
        listing_.irc_received(arrived, now);
        carry_out();
    }
    if (chat_ && ended(state)) {
        chat_.reset();
        chat_open_ = false;
        listing_.irc_failed(now);
        carry_out();
    }
}

void ServerListing::move_leaving() {
    std::erase_if(leaving_, [](network::TcpStream& stream) { return ended(stream.update()); });
}

}  // namespace wh::wormnet

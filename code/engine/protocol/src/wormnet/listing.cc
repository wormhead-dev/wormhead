// SPDX-License-Identifier: GPL-3.0-or-later
// A hosted game's listing: Login, channel scheme and IRC JOIN, Create, the
// wait for its answer, and Close / Failed.
#include <wh/protocol/wormnet/listing.hh>

#include <wormnet/text.hh>

#include <utility>

namespace wh::protocol::wormnet {

namespace {

constexpr std::string_view ERROR_COMMAND = "ERROR";
constexpr std::string_view JOIN_COMMAND = "JOIN";
constexpr std::string_view PING_COMMAND = "PING";
constexpr int LAST_NICK_ATTEMPT = 9;

std::string_view channel_name(std::string_view channel) {
    if (channel.starts_with('#')) {
        channel.remove_prefix(1);
    }

    return channel;
}

}  // namespace

void Listing::start(std::int64_t /*now*/) {
    if (step_ != ListingStep::IDLE) {
        return;
    }

    step_ = ListingStep::LOGGING_IN;
    waiting_ = Waiting::LOGIN;
    get(http::login_path());
}

void Listing::tick(std::int64_t now) {
    if (step_ == ListingStep::JOINING && on_irc_ && now - irc_started_ >= IRC_TIME_LIMIT) {
        leave_irc(irc::quit_line());
        create(now);
        return;
    }

    // The wait's unsigned "more than 30 000 ms".
    if (step_ != ListingStep::CREATING || now - created_ <= CREATE_TIME_LIMIT) {
        return;
    }

    // A Create still on its way may list the game after all: taken off then.
    left_early_ = waiting_ == Waiting::CREATE;
    end(ListingError::TIMED_OUT);
}

void Listing::http_answered(std::span<const std::uint8_t> response, std::string_view local_address, std::int64_t now) {
    const Waiting waited = std::exchange(waiting_, Waiting::NOTHING);
    const http::Response answer = http::parse_response(response);
    for (const http::Cookie& cookie : answer.cookies) {
        http::store_cookie(cookies_, cookie);
    }

    if (answer.user_id) {
        user_id_ = http::kept_id(*answer.user_id);
        headers_.user_server_ident = http::kept_header_value(user_id_);
    }

    if (answer.player_level) {
        headers_.user_level = http::kept_header_value(*answer.player_level);
    }

    if (waited == Waiting::LOGIN && step_ == ListingStep::LOGGING_IN) {
        if (!answer.ok() || answer.error) {
            server_message_ = answer.error.value_or(std::string());
            end(ListingError::SERVER_REFUSED);
            return;
        }

        if (options_.game.address.empty()) {
            options_.game.address = std::string(local_address);
        }

        if (!http::listable_address(options_.game.address)) {
            end(ListingError::UNLISTABLE_ADDRESS);
            return;
        }

        irc_server_ = page::find_irc_server(answer.body);
        if (irc_server_) {
            step_ = ListingStep::JOINING;
            waiting_ = Waiting::SCHEME;
            get(http::request_channel_scheme_path(options_.game.channel));
            return;
        }

        create(now);
        return;
    }

    if (waited == Waiting::SCHEME && step_ == ListingStep::JOINING) {
        connect_irc(now);
        return;
    }

    if (waited != Waiting::CREATE) {
        return;
    }

    if (left_early_) {
        left_early_ = false;

        if (answer.game_id && !answer.game_id->empty()) {
            waiting_ = Waiting::TAKE_OFF;
            get(http::failed_game_path(http::kept_id(*answer.game_id), user_id_));
        }

        return;
    }

    created(answer);
}

void Listing::http_failed(std::int64_t now) {
    const Waiting waited = std::exchange(waiting_, Waiting::NOTHING);
    if (waited == Waiting::LOGIN && step_ == ListingStep::LOGGING_IN) {
        end(ListingError::SERVER_UNREACHABLE);
        return;
    }

    if (waited == Waiting::SCHEME && step_ == ListingStep::JOINING) {
        connect_irc(now);
        return;
    }

    // A Create that failed gives no id: the wait runs its time out.
    if (waited == Waiting::CREATE) {
        left_early_ = false;
    }
}

void Listing::irc_connected() {
    if (!on_irc_ || step_ != ListingStep::JOINING || irc_open_) {
        return;
    }

    irc_open_ = true;
    requests_.emplace_back(IrcSend{irc::registration(irc_server_.value().password, nick_, options_.identity)});
}

void Listing::irc_received(std::span<const std::uint8_t> bytes, std::int64_t now) {
    if (!on_irc_) {
        return;
    }

    lines_.push(bytes);

    while (on_irc_) {
        const auto line = lines_.next();
        if (!line) {
            return;
        }

        if (const auto message = irc::parse_message(*line)) {
            handle_irc(*message, now);
        }
    }
}

void Listing::irc_failed(std::int64_t now) {
    if (!on_irc_) {
        return;
    }

    irc_open_ = false;
    leave_irc(irc::quit_line());

    if (step_ == ListingStep::JOINING) {
        create(now);
    }
}

void Listing::close_game() {
    if (step_ != ListingStep::LISTED) {
        return;
    }

    end(ListingError::NONE);
    waiting_ = Waiting::TAKE_OFF;
    // An unranked game: no host or guest id, the game type "0".
    http::CloseGame closing;
    closing.game_id = game_id_;
    closing.name = options_.game.name;
    get(http::close_game_path(closing));
}

void Listing::leave() {
    if (step_ == ListingStep::LISTED) {
        end(ListingError::NONE);
        waiting_ = Waiting::TAKE_OFF;
        get(http::failed_game_path(game_id_, user_id_));
        return;
    }

    if (step_ == ListingStep::LOGGING_IN || step_ == ListingStep::JOINING || step_ == ListingStep::CREATING) {
        left_early_ = waiting_ == Waiting::CREATE;
        end(ListingError::NONE);
    }
}

std::vector<BrowseRequest> Listing::take_requests() { return std::exchange(requests_, {}); }

void Listing::get(std::string_view path) {
    requests_.emplace_back(
        HttpGet{options_.host, options_.port,
                http::request_text(options_.host, options_.port, path, options_.identity.edition, cookies_, headers_)});
}

void Listing::connect_irc(std::int64_t now) {
    irc_started_ = now;
    on_irc_ = true;
    irc_open_ = false;
    lines_ = {};
    nick_base_ = irc::nick_from(options_.game.nick);
    nick_ = nick_base_;
    nick_attempts_ = 0;
    requests_.emplace_back(IrcConnect{irc_server_.value().host, irc_server_.value().port});
}

void Listing::handle_irc(const irc::Message& message, std::int64_t now) {
    if (text::equal_folded(message.command, PING_COMMAND)) {
        requests_.emplace_back(IrcSend{irc::pong_line(message)});
        return;
    }

    if (text::equal_folded(message.command, ERROR_COMMAND)) {
        irc_open_ = false;
        leave_irc(irc::quit_line());

        if (step_ == ListingStep::JOINING) {
            create(now);
        }

        return;
    }

    if (step_ != ListingStep::JOINING) {
        return;
    }

    const std::string_view joined_channel = channel_name(message.parameter(0));
    if (text::equal_folded(message.command, JOIN_COMMAND) && text::equal_folded(message.source, nick_) &&
        !joined_channel.empty() && text::equal_folded(joined_channel, channel_name(options_.game.channel))) {
        joined_ = true;
        options_.game.nick = nick_;
        create(now);
        return;
    }

    const irc::Numeric numeric = message.numeric().value_or(irc::Numeric{});
    switch (numeric) {
    case irc::Numeric::WELCOME:
        requests_.emplace_back(IrcSend{irc::join_line(options_.game.channel)});
        break;
    case irc::Numeric::ERRONEOUS_NICK:
    case irc::Numeric::NICK_IN_USE:
    case irc::Numeric::NICK_COLLISION:
        try_nick(numeric, now);
        break;
    case irc::Numeric::BANNED:
        leave_irc(irc::quit_line());
        create(now);
        break;
    default:
        if (irc::join_refused(numeric)) {
            leave_irc(irc::quit_line());
            create(now);
        }

        break;
    }
}

void Listing::try_nick(irc::Numeric numeric, std::int64_t now) {
    ++nick_attempts_;

    if (nick_attempts_ > LAST_NICK_ATTEMPT) {
        leave_irc(irc::quit_line());
        create(now);
        return;
    }

    if (numeric == irc::Numeric::ERRONEOUS_NICK) {
        nick_base_ = irc::nick_from("");
    }

    nick_ = irc::nick_attempt(nick_base_, nick_attempts_);
    requests_.emplace_back(IrcSend{irc::nick_line(nick_)});
}

void Listing::leave_irc(std::string_view quit) {
    if (!on_irc_) {
        return;
    }

    if (irc_open_) {
        requests_.emplace_back(IrcSend{std::string(quit)});
    }

    requests_.emplace_back(IrcClose{});
    on_irc_ = false;
    irc_open_ = false;
}

void Listing::create(std::int64_t now) {
    step_ = ListingStep::CREATING;
    created_ = now;
    waiting_ = Waiting::CREATE;
    get(http::create_game_path(options_.game));
}

void Listing::created(const http::Response& answer) {
    // The wait looks at the server's message first.
    if (answer.error || answer.information) {
        server_message_ = answer.error ? *answer.error : *answer.information;
        end(ListingError::SERVER_REFUSED);
        return;
    }

    if (answer.game_id && !answer.game_id->empty()) {
        game_id_ = http::kept_id(*answer.game_id);
        step_ = ListingStep::LISTED;
        leave_irc(irc::hosting_quit_line(options_.game.name));
    }
}

void Listing::end(ListingError error) {
    leave_irc(irc::quit_line());
    step_ = ListingStep::ENDED;
    error_ = error;
}

}  // namespace wh::protocol::wormnet

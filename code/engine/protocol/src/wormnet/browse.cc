// SPDX-License-Identifier: GPL-3.0-or-later
// The browse list's rounds: Login.asp, the IRC channel list and each channel's
// GameList.asp.
#include <wh/protocol/wormnet/browse.hh>

#include <algorithm>
#include <string>
#include <utility>

namespace wh::protocol::wormnet {

namespace {

constexpr std::string_view ERROR_COMMAND = "ERROR";
constexpr std::string_view PING_COMMAND = "PING";
constexpr int LAST_NICK_ATTEMPT = 9;

}  // namespace

void Browser::refresh(std::int64_t now) {
    if (busy()) {
        return;
    }

    error_ = BrowseError::NONE;
    server_message_.clear();

    if (!irc_server_) {
        step_ = BrowseStep::LOGGING_IN;
        get(http::login_path());
        return;
    }

    if (channels_listed_ < 0 || now - channels_listed_ >= CHANNEL_LIST_INTERVAL) {
        list_channels(now);
        return;
    }

    list_games();
    next_game_list(now);
}

void Browser::tick(std::int64_t now) {
    if (step_ == BrowseStep::WAITING && now >= next_round_) {
        refresh(now);
        return;
    }

    if (step_ == BrowseStep::LISTING_CHANNELS && now - irc_started_ >= IRC_TIME_LIMIT) {
        end_round(BrowseError::TIMED_OUT, now);
    }
}

void Browser::http_answered(std::span<const std::uint8_t> response, std::int64_t now) {
    if (step_ != BrowseStep::LOGGING_IN && step_ != BrowseStep::LISTING_GAMES) {
        return;
    }

    const http::Response answer = http::parse_response(response);
    for (const http::Cookie& cookie : answer.cookies) {
        http::store_cookie(cookies_, cookie);
    }

    const bool usable = answer.ok() && !answer.error;

    if (step_ == BrowseStep::LISTING_GAMES) {
        if (usable) {
            channels_[game_index_].games = page::game_rows(answer.body);
            channels_[game_index_].games_read = true;
        } else {
            ++game_lists_failed_;
        }

        ++game_index_;
        next_game_list(now);
        return;
    }

    if (!usable) {
        server_message_ = answer.error.value_or(std::string());
        end_round(BrowseError::SERVER_REFUSED, now);
        return;
    }

    irc_server_ = page::find_irc_server(answer.body);

    if (!irc_server_) {
        end_round(BrowseError::NO_IRC_SERVER, now);
        return;
    }

    list_channels(now);
}

void Browser::http_failed(std::int64_t now) {
    if (step_ == BrowseStep::LOGGING_IN) {
        end_round(BrowseError::SERVER_UNREACHABLE, now);
        return;
    }

    if (step_ == BrowseStep::LISTING_GAMES) {
        ++game_lists_failed_;
        ++game_index_;
        next_game_list(now);
    }
}

void Browser::irc_connected() {
    if (step_ != BrowseStep::LISTING_CHANNELS) {
        return;
    }

    irc_open_ = true;
    requests_.emplace_back(IrcSend{irc::registration(irc_server_.value().password, nick_, options_.identity)});
}

void Browser::irc_received(std::span<const std::uint8_t> bytes, std::int64_t now) {
    if (step_ != BrowseStep::LISTING_CHANNELS) {
        return;
    }

    lines_.push(bytes);

    while (step_ == BrowseStep::LISTING_CHANNELS) {
        const auto line = lines_.next();
        if (!line) {
            return;
        }

        if (const auto message = irc::parse_message(*line)) {
            handle(*message, now);
        }
    }
}

void Browser::irc_failed(std::int64_t now) {
    if (step_ == BrowseStep::LISTING_CHANNELS) {
        end_round(irc_open_ ? BrowseError::IRC_CLOSED : BrowseError::IRC_UNREACHABLE, now);
    }
}

std::vector<BrowseRequest> Browser::take_requests() { return std::exchange(requests_, {}); }

void Browser::get(std::string_view path) {
    requests_.emplace_back(
        HttpGet{options_.host, options_.port,
                http::request_text(options_.host, options_.port, path, options_.identity.edition, cookies_)});
}

void Browser::list_channels(std::int64_t now) {
    step_ = BrowseStep::LISTING_CHANNELS;
    irc_started_ = now;
    irc_open_ = false;
    lines_ = {};
    nick_base_ = options_.nick;
    nick_ = nick_base_;
    nick_attempts_ = 0;
    listed_.clear();
    requests_.emplace_back(IrcConnect{irc_server_.value().host, irc_server_.value().port});
}

void Browser::list_games() {
    step_ = BrowseStep::LISTING_GAMES;
    game_index_ = 0;
    game_lists_failed_ = 0;
}

void Browser::next_game_list(std::int64_t now) {
    if (game_index_ < channels_.size()) {
        get(http::game_list_path(channels_[game_index_].channel.name));
        return;
    }

    updated_ = now;
    const bool all_failed = !channels_.empty() && game_lists_failed_ == channels_.size();
    end_round(all_failed ? BrowseError::SERVER_UNREACHABLE : BrowseError::NONE, now);
}

void Browser::end_round(BrowseError error, std::int64_t now) {
    if (step_ == BrowseStep::LISTING_CHANNELS) {
        requests_.emplace_back(IrcClose{});
    }

    if (error == BrowseError::IRC_UNREACHABLE) {
        // The next round logs in again, in case the server moved.
        irc_server_.reset();
    }

    step_ = BrowseStep::WAITING;
    error_ = error;
    next_round_ = now + GAME_LIST_INTERVAL;
}

void Browser::handle(const irc::Message& message, std::int64_t now) {
    if (message.command == PING_COMMAND) {
        requests_.emplace_back(IrcSend{irc::pong_line(message)});
        return;
    }

    if (message.command == ERROR_COMMAND) {
        end_round(BrowseError::IRC_CLOSED, now);
        return;
    }

    // A command that is not a numeric reads as 0, which names none.
    const irc::Numeric numeric = message.numeric().value_or(irc::Numeric{});
    switch (numeric) {
    case irc::Numeric::WELCOME:
        requests_.emplace_back(IrcSend{irc::list_line()});
        break;
    case irc::Numeric::LIST_START:
        listed_.clear();
        break;
    case irc::Numeric::LIST:
        if (const auto channel = irc::listed_channel(message)) {
            const auto same = std::ranges::find(listed_, channel->name, &irc::ListedChannel::name);
            if (same == listed_.end()) {
                listed_.push_back(*channel);
            } else {
                *same = *channel;
            }
        }

        break;
    case irc::Numeric::LIST_END:
        end_channel_list(now);
        break;
    case irc::Numeric::ERRONEOUS_NICK:
    case irc::Numeric::NICK_IN_USE:
    case irc::Numeric::NICK_COLLISION:
        try_nick(numeric, now);
        break;
    case irc::Numeric::BANNED:
        end_round(BrowseError::BANNED, now);
        break;
    default:
        break;
    }
}

void Browser::end_channel_list(std::int64_t now) {
    requests_.emplace_back(IrcSend{irc::quit_line()});
    requests_.emplace_back(IrcClose{});

    std::vector<ChannelGames> channels;
    channels.reserve(listed_.size());

    for (const irc::ListedChannel& listed : listed_) {
        ChannelGames entry{listed, {}, false};
        const auto known = std::ranges::find(
            channels_, listed.name, [](const ChannelGames& games) -> const std::string& { return games.channel.name; });
        if (known != channels_.end()) {
            entry.games = known->games;
            entry.games_read = known->games_read;
        }

        channels.push_back(std::move(entry));
    }

    std::ranges::stable_sort(channels, {}, [](const ChannelGames& games) { return games.channel.icon; });
    channels_ = std::move(channels);
    channels_listed_ = now;

    list_games();
    next_game_list(now);
}

void Browser::try_nick(irc::Numeric numeric, std::int64_t now) {
    ++nick_attempts_;

    if (nick_attempts_ > LAST_NICK_ATTEMPT) {
        end_round(BrowseError::NICK_REFUSED, now);
        return;
    }

    // A nick the server calls erroneous gives way to the plain one.
    if (numeric == irc::Numeric::ERRONEOUS_NICK) {
        nick_base_ = irc::nick_from("");
    }

    nick_ = irc::nick_attempt(nick_base_, nick_attempts_);
    requests_.emplace_back(IrcSend{irc::nick_line(nick_)});
}

}  // namespace wh::protocol::wormnet

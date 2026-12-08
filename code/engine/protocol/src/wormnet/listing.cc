// SPDX-License-Identifier: GPL-3.0-or-later
// A hosted game's listing: the Create, the wait for its answer, and the Close
// and Failed the loading dialog sends.
#include <wh/protocol/wormnet/listing.hh>

#include <utility>

namespace wh::protocol::wormnet {

void Listing::start(std::int64_t /*now*/) {
    if (step_ != ListingStep::IDLE) {
        return;
    }

    step_ = ListingStep::LOGGING_IN;
    waiting_ = Waiting::LOGIN;
    get(http::login_path());
}

void Listing::tick(std::int64_t now) {
    // The wait's unsigned "more than 0x7530 ms".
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
    }

    if (waited == Waiting::LOGIN && step_ == ListingStep::LOGGING_IN) {
        if (!answer.ok() || answer.error) {
            server_message_ = answer.error.value_or(std::string());
            end(ListingError::SERVER_REFUSED);
            return;
        }

        create(local_address, now);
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

void Listing::http_failed(std::int64_t /*now*/) {
    const Waiting waited = std::exchange(waiting_, Waiting::NOTHING);
    if (waited == Waiting::LOGIN && step_ == ListingStep::LOGGING_IN) {
        end(ListingError::SERVER_UNREACHABLE);
        return;
    }

    // A Create that failed gives no id: the wait runs its time out.
    if (waited == Waiting::CREATE) {
        left_early_ = false;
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

    if (step_ == ListingStep::LOGGING_IN || step_ == ListingStep::CREATING) {
        left_early_ = waiting_ == Waiting::CREATE;
        end(ListingError::NONE);
    }
}

std::vector<HttpGet> Listing::take_requests() { return std::exchange(requests_, {}); }

void Listing::get(std::string_view path) {
    requests_.emplace_back(HttpGet{options_.host, options_.port,
                                   http::request_text(options_.host, options_.port, path, options_.edition, cookies_)});
}

void Listing::create(std::string_view local_address, std::int64_t now) {
    if (options_.game.address.empty()) {
        options_.game.address = std::string(local_address);
    }

    if (!http::listable_address(options_.game.address)) {
        end(ListingError::UNLISTABLE_ADDRESS);
        return;
    }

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
    }
}

void Listing::end(ListingError error) {
    step_ = ListingStep::ENDED;
    error_ = error;
}

}  // namespace wh::protocol::wormnet

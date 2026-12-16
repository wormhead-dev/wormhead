// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/wormnet/hosted_game.hh>

#include <lan_record.hh>
#include <server/proxy_link.hh>
#include <server/server_listing.hh>
#include <wire_text.hh>

#include <wh/protocol/wormnet/irc.hh>
#include <wh/protocol/wormnet/listing.hh>

#include <utility>

namespace wh::wormnet {

namespace {

namespace lan = protocol::lan;

constexpr std::uint16_t BYTE_MASK = 0xFF;
constexpr unsigned BYTE_BITS = 8;

HostedError error_of(ProxyStep step) {
    switch (step) {
    case ProxyStep::REFUSED:
        return HostedError::PROXY_REFUSED;
    case ProxyStep::TIMED_OUT:
        return HostedError::PROXY_TIMED_OUT;
    case ProxyStep::REACHING:
    case ProxyStep::OPEN:
    case ProxyStep::UNREACHABLE:
    case ProxyStep::LOST:
        break;
    }
    return HostedError::PROXY_UNREACHABLE;
}

HostedError error_of(protocol::wormnet::ListingError error) {
    switch (error) {
    case protocol::wormnet::ListingError::SERVER_UNREACHABLE:
        return HostedError::WORMNET_UNREACHABLE;
    case protocol::wormnet::ListingError::TIMED_OUT:
        return HostedError::WORMNET_TIMED_OUT;
    case protocol::wormnet::ListingError::UNLISTABLE_ADDRESS:
        return HostedError::NO_ADDRESS;
    case protocol::wormnet::ListingError::NONE:
    case protocol::wormnet::ListingError::SERVER_REFUSED:
        break;
    }
    return HostedError::WORMNET_REFUSED;
}

}  // namespace

HostedGame::HostedGame(const HostedGameOptions& options, std::int64_t now)
    : nick_(protocol::wormnet::irc::nick_from(options.player))
    , name_(wire_from_utf8(options.name))
    , password_(options.password)
    , wormnet_(options.wormnet) {
    // The ports first: a game that cannot take players asks nobody to list it.
    auto listener = network::TcpListener::open(options.game_at);
    if (!listener.has_value()) {
        fail(HostedError::PORT_TAKEN);
        return;
    }
    listener_ = std::move(listener).value();
    port_ = listener_->local_endpoint().value_or(options.game_at).port;

    if (options.local) {
        local_ = LanRecord::open(options.local->answer_at, options.local->announce_at);
        if (!local_) {
            fail(HostedError::LIST_PORT_TAKEN);
            return;
        }
    }

    if (wormnet_ && wormnet_->proxy) {
        status_ = HostedStatus::REACHING_PROXY;
        proxy_ = std::make_unique<ProxyLink>(std::string(wormnet_->proxy->host), wormnet_->proxy->port, now);
    } else if (wormnet_) {
        // Hosted directly, the game is listed at its own port.
        list(*wormnet_, wormnet_->address, port_, now);
    } else {
        open();
    }
}

HostedGame::~HostedGame() = default;

void HostedGame::update(std::int64_t now) {
    if (listing_) {
        listing_->update(now);
    }
    if (status_ == HostedStatus::FAILED || status_ == HostedStatus::CLOSED) {
        return;
    }

    // The proxy's link is there only for a game through the proxy.
    if (proxy_ && wormnet_ && wormnet_->proxy) {
        follow_proxy(*wormnet_, *wormnet_->proxy, now);
    }
    if (status_ == HostedStatus::LISTING) {
        follow_listing();
    }
    if (local_) {
        local_->update(record());
    }
}

void HostedGame::start() {
    if (status_ != HostedStatus::OPEN) {
        return;
    }
    status_ = HostedStatus::STARTED;
    listener_.reset();
    if (local_) {
        local_->announce(record());
    }
    if (listing_) {
        listing_->close_game();
    }
}

void HostedGame::close() {
    status_ = HostedStatus::CLOSED;
    shut();
}

std::string_view HostedGame::listed_address() const {
    return listing_ && !(wormnet_ && wormnet_->proxy) ? std::string_view(listing_->listing().address())
                                                      : std::string_view();
}

bool HostedGame::proxy_lost() const { return proxy_ && proxy_->step() == ProxyStep::LOST; }

std::optional<std::uint16_t> HostedGame::proxy_port() const { return proxy_ ? proxy_->game_port() : std::nullopt; }

bool HostedGame::wormnet_joined_channel() const { return listing_ && listing_->listing().joined(); }

bool HostedGame::telling_wormnet() const { return listing_ && listing_->busy(); }

std::string_view HostedGame::game_id() const {
    if (status_ != HostedStatus::OPEN && status_ != HostedStatus::STARTED) {
        return {};
    }
    return listing_ ? std::string_view(listing_->listing().game_id()) : lan::GAME_ID;
}

std::optional<HostedPlayer> HostedGame::take_player() {
    if (status_ != HostedStatus::OPEN) {
        return std::nullopt;
    }
    if (std::optional<network::TcpStream> player = listener_ ? listener_->accept() : std::nullopt) {
        // None for a connection the other side already broke.
        const std::optional<network::Endpoint> from = player->remote_endpoint();
        return HostedPlayer{.connection = std::move(player).value(),
                            .address = from ? from->address : network::ANY_ADDRESS};
    }
    if (std::optional<network::TcpStream> player = proxy_ ? proxy_->take_player() : std::nullopt) {
        return HostedPlayer{.connection = std::move(player).value(), .address = network::LOOPBACK};
    }
    return std::nullopt;
}

void HostedGame::follow_proxy(const HostedOnWormnet& wormnet, const WormnatProxy& through, std::int64_t now) {
    proxy_->update(now, status_ == HostedStatus::OPEN);
    const ProxyStep step = proxy_->step();
    const bool opening = status_ == HostedStatus::REACHING_PROXY || status_ == HostedStatus::LISTING;

    if (opening && step != ProxyStep::REACHING && step != ProxyStep::OPEN) {
        // A game nobody reaches is not opened. Once it is open, the players
        // in it are worth more than the ones who can no longer come.
        fail(error_of(step));
    } else if (const std::optional<std::uint16_t> port = proxy_->game_port();
               status_ == HostedStatus::REACHING_PROXY && port) {
        // The address is the proxy's with the game's port there, which
        // leaves the game port's own field as the server's default.
        list(wormnet, protocol::wormnat::advertised_address(through.host, *port),
             protocol::wormnet::http::DEFAULT_GAME_PORT, now);
    }
}

void HostedGame::follow_listing() {
    const protocol::wormnet::Listing& listing = listing_->listing();
    if (listing.step() == protocol::wormnet::ListingStep::LISTED) {
        nick_ = listing.nick();
        open();
    } else if (listing.step() == protocol::wormnet::ListingStep::ENDED) {
        server_message_ = utf8_from_wire(listing.server_message());
        fail(error_of(listing.error()));
    }
}

void HostedGame::list(const HostedOnWormnet& wormnet, const std::string& address, std::int32_t port, std::int64_t now) {
    protocol::wormnet::ListingOptions options;
    options.host = wormnet.host;
    options.port = wormnet.port;
    const std::uint16_t country = protocol::wormnet::http::country_word(wormnet.country);
    const std::int32_t flag = protocol::wormnet::http::country_flag_index(wormnet.country);
    options.identity.flag = flag;
    if (country != 0) {
        options.identity.country = {static_cast<char>(country & BYTE_MASK),
                                    static_cast<char>((country >> BYTE_BITS) & BYTE_MASK)};
    }
    options.game = {.name = name_,
                    .address = address,
                    .port = port,
                    .nick = nick_,
                    .password = password_,
                    .channel = wormnet.channel,
                    .loc = flag,
                    .country = country};
    status_ = HostedStatus::LISTING;
    listing_ = std::make_unique<ServerListing>(std::move(options), now);
}

void HostedGame::open() {
    status_ = HostedStatus::OPEN;
    if (local_) {
        local_->announce(record());
    }
}

void HostedGame::fail(HostedError error) {
    status_ = HostedStatus::FAILED;
    error_ = error;
    shut();
}

void HostedGame::shut() {
    listener_.reset();
    local_.reset();
    proxy_.reset();
    if (listing_) {
        listing_->leave();
    }
}

lan::Game HostedGame::record() const {
    return {
        .name = name_, .host = nick_, .password = password_, .joinable = status_ == HostedStatus::OPEN, .port = port_};
}

}  // namespace wh::wormnet

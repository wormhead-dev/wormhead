// SPDX-License-Identifier: GPL-3.0-or-later
#include <lan_record.hh>

namespace wh::wormnet {

namespace {

namespace lan = protocol::lan;

// The most one update reads, so a flood cannot hold a frame.
constexpr int QUERIES_PER_UPDATE = 64;

}  // namespace

std::unique_ptr<LanRecord> LanRecord::open(network::Endpoint answer_at, std::optional<network::Endpoint> announce_at) {
    auto socket = network::UdpSocket::open(answer_at);
    // A system that refuses broadcasts is not one a test on loopback has.
    if (!socket.has_value() || (announce_at && !socket.value().allow_broadcast())) {
        return nullptr;
    }
    return std::make_unique<LanRecord>(std::move(socket).value(), announce_at);
}

void LanRecord::update(const lan::Game& game) {
    for (int query = 0; query < QUERIES_PER_UPDATE; ++query) {
        const std::optional<network::Datagram> datagram = socket_.receive();
        if (!datagram) {
            break;
        }
        if (queries_.asks_for_record(datagram->bytes) && game.joinable) {
            // An answer the system does not take is made up for by the
            // list's next query.
            static_cast<void>(socket_.send(datagram->from, lan::game_answer(game)));
        }
    }
}

void LanRecord::announce(const lan::Game& game) {
    if (announce_at_) {
        // The lists ask by themselves too.
        static_cast<void>(socket_.send(*announce_at_, lan::game_answer(game)));
    }
}

}  // namespace wh::wormnet

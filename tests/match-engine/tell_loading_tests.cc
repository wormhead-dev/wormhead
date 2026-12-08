// SPDX-License-Identifier: GPL-3.0-or-later
// wh::match_engine::tell_loading: the percent an online round's other
// machines are told, at once, as command 10.
#include <wh/match_engine/tell_loading.hh>
#include <wh/protocol/session/session.hh>

#include <support/session_links.hh>

#include <catch2/catch_test_macros.hpp>

#include <cstddef>
#include <cstdint>

namespace {

namespace session = wh::protocol::session;

constexpr std::int32_t LOGIC_VERSION = 500;

// A session of two machines over `link`, this one `local`.
session::Setup two_machines(std::size_t local, session::Link* link) {
    return session::Setup::make({.peers = 2,
                                 .local = local,
                                 .logic_version = LOGIC_VERSION,
                                 .peer_versions = {LOGIC_VERSION, LOGIC_VERSION}},
                                {link})
        .value();
}

}  // namespace

TEST_CASE("a published percent goes to the other machines at once, as command 10", "[tell_loading]") {
    constexpr std::uint32_t LOADING_PERCENT = 10;
    constexpr std::int32_t PERCENT = 40;
    wh::protocol::test::Wire wire;
    session::Session host(two_machines(0, &wire.host_end));
    session::Session guest(two_machines(1, &wire.client_end));

    wh::match_engine::tell_loading(guest, PERCENT);
    // Sent with no tick of the session's.
    CHECK(wire.client_end.sent.size() == 1);

    host.service();
    REQUIRE(host.inbound(1).count() == 1);
    const session::InboundCommand told = session::inbound_command(host.inbound(1).front());
    CHECK(told.id == LOADING_PERCENT);
    CHECK(told.payload.size() == 4);
    CHECK(told.payload[0] == PERCENT);

    // The host tells its guest too.
    wh::match_engine::tell_loading(host, 100);
    guest.service();
    REQUIRE(guest.inbound(0).count() == 1);
    CHECK(session::inbound_command(guest.inbound(0).front()).payload[0] == 100);
}

// SPDX-License-Identifier: GPL-3.0-or-later
// Reaching objects by their registry keys: the object lookup and
// the object's message.
#include <match/send.hh>

#include <support/test_match.hh>

#include <catch2/catch_test_macros.hpp>

using namespace wh::sim;
using wh::sim::testing::TestMatch;

TEST_CASE("an object is found by its two keys, the newest live one when several share them", "[registry]") {
    TestMatch match({2});
    CHECK(find_team(match.state.objects, 1) == match.teams[0]);
    CHECK(find_worm(match.state.objects, 1, 2) == match.worm_id(1, 2));
    CHECK(find_team(match.state.objects, 2) == NO_OBJECT);
    CHECK(find_registered(match.state.objects, 0, RegistryKind::LANDSCAPE) == match.landscape);
    LandscapeEntity second{};
    second.keys = {.first = 0, .second = static_cast<std::uint8_t>(RegistryKind::LANDSCAPE)};
    const ObjectId newer = match.state.objects.add(match.root, second);
    CHECK(find_registered(match.state.objects, 0, RegistryKind::LANDSCAPE) == newer);
    match.state.objects.remove(newer);
    CHECK(find_registered(match.state.objects, 0, RegistryKind::LANDSCAPE) == match.landscape);
}

TEST_CASE("a message for keys no object has goes nowhere", "[registry]") {
    TestMatch match({1});
    bool to_team_1 = false;
    bool to_team_7 = true;
    match.call(match.root, [&](auto&, MatchDelivery& delivery) {
        const Message wait{.id = MessageId::WAIT, .sender = delivery.self()};
        to_team_1 = send_registered(delivery, 1, RegistryKind::TEAM, wait);
        to_team_7 = send_registered(delivery, 7, RegistryKind::TEAM, wait);
    });
    CHECK(to_team_1);
    CHECK_FALSE(to_team_7);
}

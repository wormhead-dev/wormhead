// SPDX-License-Identifier: GPL-3.0-or-later
// The manager's event listeners as the match setup builds them
// (manager/event_listener_construct.hh).
#include <manager/event_listener.hh>
#include <manager/event_listener_construct.hh>

#include <catch2/catch_test_macros.hpp>

using namespace wh::sim;

namespace {

MatchState with_manager() {
    MatchState match;
    match.objects.add_root(Manager{});
    return match;
}

}  // namespace

TEST_CASE("the projectiles' listener passes message OLD_RULE_ON on only before logic version -1", "[event_listener]") {
    MatchState match = with_manager();
    match.settings.logic_version = -2;
    const ObjectId old = construct_projectile_listener(match, match.objects.root());
    CHECK(passes_on(match.objects.get<EventListener>(old), MessageId::OLD_RULE_ON));
    match.settings.logic_version = -1;
    const ObjectId listener = construct_projectile_listener(match, match.objects.root());
    const auto& made = match.objects.get<EventListener>(listener);
    CHECK_FALSE(passes_on(made, MessageId::OLD_RULE_ON));
    CHECK(passes_on(made, MessageId::ANNOUNCE));
    CHECK(made.keys.second == 0x19);
}

TEST_CASE("the effects' and fires' listeners pass on their own sets", "[event_listener]") {
    MatchState match = with_manager();
    const auto& effects = match.objects.get<EventListener>(construct_effect_listener(match, match.objects.root()));
    CHECK(passes_on(effects, MessageId::PRESENTATION));
    CHECK_FALSE(passes_on(effects, MessageId::EXPLOSION));
    const auto& fires = match.objects.get<EventListener>(construct_fire_listener(match, match.objects.root()));
    CHECK(passes_on(fires, MessageId::TURN_OVER));
    CHECK(fires.keys.second == 0x17);
}

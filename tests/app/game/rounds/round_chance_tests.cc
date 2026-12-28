// SPDX-License-Identifier: GPL-3.0-or-later
// What chance decides in a round of an online match with Immediate turn end:
// the shots a player saw on the recording stage hit as hard in the play-out,
// whatever the other players' worms do meanwhile.
#include <rounds/round_playback.hh>
#include <rounds/stage_rig.hh>

#include <wh/controls/devices/devices.hh>
#include <wh/controls/events/key.hh>
#include <wh/ids/weapon.hh>
#include <wh/math/fixed.hh>
#include <wh/sim/state/match_state.hh>
#include <wh/sim/state/projectile.hh>

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <cstddef>
#include <cstdint>
#include <utility>
#include <variant>
#include <vector>

using wh::controls::Devices;
using wh::controls::Key;
using wh::game::RoundInput;
using wh::game::testing::pick_weapon;
using wh::game::testing::set_key;
using wh::game::testing::StageRig;
using wh::game::testing::team_worms;
using wh::game::testing::WormSeen;
using wh::math::Fixed;
using wh::sim::MatchState;
using wh::sim::Weapon;

namespace {

constexpr int PICKS_AT = 10;
constexpr int TURNS_AT = 40;

// The worms of the team shot at, and where the shooter's projectiles are.
struct Seen {
    std::vector<WormSeen> worms;
    std::vector<std::pair<std::int32_t, std::int32_t>> projectiles;
};

Seen seen_in(const MatchState& match) {
    Seen seen{.worms = team_worms(match, 2), .projectiles = {}};
    for (const auto& node : match.objects) {
        const auto* const projectile = std::get_if<wh::sim::Projectile>(&node.kind);
        if (projectile != nullptr) {
            seen.projectiles.emplace_back(projectile->entity.block.x.raw(), projectile->entity.block.y.raw());
        }
    }

    return seen;
}

}  // namespace

TEST_CASE("a weapon with chance in it hits in the play-out as it did in the recording",
          "[game][online][simultaneous]") {
    struct Shot {
        Weapon weapon;
        Key group;
        int held;       // frames the fire key stays down
        int target_at;  // pixels to the shooter's left
    };

    const Shot shot = GENERATE(Shot{Weapon::UZI, Key::F3, 2, 60}, Shot{Weapon::SHOTGUN, Key::F3, 2, 60},
                               Shot{Weapon::MINIGUN, Key::F3, 2, 60}, Shot{Weapon::CLUSTER_BOMB, Key::F2, 8, 60});
    CAPTURE(std::to_underlying(shot.weapon));

    constexpr int FIRES_AT = 400;
    constexpr std::int32_t SHOOTER_X = 400;
    constexpr std::int32_t WALKER_X = 580;
    StageRig rig({.turn_seconds = 10});
    rig.put_worm(1, 1, SHOOTER_X);
    rig.put_worm(1, 2, SHOOTER_X + 80);
    rig.put_worm(2, 1, WALKER_X);
    rig.put_worm(2, 2, SHOOTER_X - shot.target_at);

    std::vector<Seen> recorded;
    const RoundInput shooter = rig.record(
        1,
        [&](int step, Devices& devices, const MatchState& match) {
            if (step >= PICKS_AT && step < TURNS_AT) {
                pick_weapon(step, devices, match, 1, shot.weapon, shot.group);
            }
            if (step == TURNS_AT || step == TURNS_AT + 1) {
                set_key(devices, Key::LEFT, step == TURNS_AT);
            }
            if (step == FIRES_AT || step == FIRES_AT + shot.held) {
                set_key(devices, Key::SPACE, step == FIRES_AT);
            }
        },
        [&](const MatchState& match) { recorded.push_back(seen_in(match)); });
    // The other player's worm walks to and fro, and rests now and then.
    const RoundInput walker = rig.record(
        2,
        [](int step, Devices& devices, const MatchState& /*match*/) {
            constexpr int WAY = 30;
            const int way = step / WAY % 3;
            set_key(devices, Key::LEFT, way == 0);
            set_key(devices, Key::RIGHT, way == 1);
        },
        [](const MatchState& /*match*/) {});

    std::vector<Seen> played;
    bool walked = false;
    rig.play_out({shooter, walker}, [&](const MatchState& match) {
        played.push_back(seen_in(match));
        walked = walked || played.back().worms.at(0).x != Fixed::from_int(WALKER_X).raw();
    });
    CHECK(walked);
    REQUIRE(played.size() >= recorded.size());
    CHECK(recorded.back().worms.at(1).health < recorded.front().worms.at(1).health);
    for (std::size_t step = 0; step < recorded.size(); ++step) {
        CAPTURE(step);
        REQUIRE(played[step].worms.at(1).health == recorded[step].worms.at(1).health);
        REQUIRE(played[step].worms.at(1).x == recorded[step].worms.at(1).x);
        REQUIRE(played[step].worms.at(1).y == recorded[step].worms.at(1).y);
        REQUIRE((played[step].projectiles == recorded[step].projectiles));
    }
}

// SPDX-License-Identifier: GPL-3.0-or-later
// What chance decides in a round of an online match with Immediate turn end:
// the shots a player saw on the recording stage hit as hard in the play-out,
// whatever the other players' worms do meanwhile.
#include <rounds/round_input.hh>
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
#include <catch2/generators/catch_generators_range.hpp>

#include <algorithm>
#include <array>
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

Seen seen_in(const MatchState& match, std::uint32_t team) {
    Seen seen{.worms = team_worms(match, team), .projectiles = {}};
    for (const auto& node : match.objects) {
        const auto* const projectile = std::get_if<wh::sim::Projectile>(&node.kind);
        if (projectile != nullptr) {
            seen.projectiles.emplace_back(projectile->entity.block.x.raw(), projectile->entity.block.y.raw());
        }
    }

    return seen;
}

// Weapons whose shots fly or burst by chance.
struct ChanceShot {
    Weapon weapon;
    Key group;
    int held;  // frames the fire key stays down
};

constexpr std::array CHANCE_SHOTS{ChanceShot{Weapon::UZI, Key::F3, 2}, ChanceShot{Weapon::SHOTGUN, Key::F3, 2},
                                  ChanceShot{Weapon::MINIGUN, Key::F3, 2},
                                  ChanceShot{Weapon::CLUSTER_BOMB, Key::F2, 8}};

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
        [&](const MatchState& match) { recorded.push_back(seen_in(match, 2)); });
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
        played.push_back(seen_in(match, 2));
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

TEST_CASE("teams that fire weapons with chance in them at once each hit as they did in their recordings",
          "[game][online][simultaneous]") {
    const std::array<ChanceShot, StageRig::PLAYERS> shots{
        CHANCE_SHOTS.at(GENERATE(range(std::size_t{0}, CHANCE_SHOTS.size()))),
        CHANCE_SHOTS.at(GENERATE(range(std::size_t{0}, CHANCE_SHOTS.size())))};
    // The second team fires with the first, or while its shots are flying.
    const int later = GENERATE(0, 7);
    CAPTURE(std::to_underlying(shots[0].weapon), std::to_underlying(shots[1].weapon), later);

    // Back to back at the ends of the land, each at its team's other worm.
    constexpr int FIRES_AT = 400;
    constexpr std::array<std::int32_t, StageRig::PLAYERS> SHOOTER_X{130, 420};
    constexpr std::array<std::int32_t, StageRig::PLAYERS> TARGET_X{70, 480};
    constexpr std::array<Key, StageRig::PLAYERS> TURNS_TO{Key::LEFT, Key::RIGHT};
    constexpr std::int32_t BETWEEN_X = 275;
    StageRig rig({.turn_seconds = 10});
    for (std::uint32_t team = 1; team <= StageRig::PLAYERS; ++team) {
        rig.put_worm(team, 1, SHOOTER_X.at(team - 1));
        rig.put_worm(team, 2, TARGET_X.at(team - 1));
    }

    std::array<std::vector<Seen>, StageRig::PLAYERS> recorded;
    std::vector<RoundInput> inputs;
    inputs.reserve(StageRig::PLAYERS);
    for (std::uint32_t team = 1; team <= StageRig::PLAYERS; ++team) {
        const ChanceShot& shot = shots.at(team - 1);
        const int fires_at = team == 1 ? FIRES_AT : FIRES_AT + later;
        inputs.push_back(rig.record(
            team,
            [&](int step, Devices& devices, const MatchState& match) {
                if (step >= PICKS_AT && step < TURNS_AT) {
                    pick_weapon(step, devices, match, team, shot.weapon, shot.group);
                }
                if (step == TURNS_AT || step == TURNS_AT + 1) {
                    set_key(devices, TURNS_TO.at(team - 1), step == TURNS_AT);
                }
                if (step == fires_at || step == fires_at + shot.held) {
                    set_key(devices, Key::SPACE, step == fires_at);
                }
            },
            [&](const MatchState& match) { recorded.at(team - 1).push_back(seen_in(match, team)); }));
    }

    std::array<std::vector<Seen>, StageRig::PLAYERS> played;
    rig.play_out(inputs, [&](const MatchState& match) {
        for (std::uint32_t team = 1; team <= StageRig::PLAYERS; ++team) {
            // Only the team's own shots fly on its side.
            Seen seen = seen_in(match, team);
            std::erase_if(seen.projectiles, [team](const auto& at) {
                return (at.first < Fixed::from_int(BETWEEN_X).raw()) != (team == 1);
            });
            played.at(team - 1).push_back(std::move(seen));
        }
    });

    for (std::uint32_t team = 1; team <= StageRig::PLAYERS; ++team) {
        const std::vector<Seen>& own = recorded.at(team - 1);
        const std::vector<Seen>& out = played.at(team - 1);
        CAPTURE(team);
        REQUIRE(own.size() > std::size_t{FIRES_AT});
        REQUIRE(out.size() >= own.size());
        // It is hurt, or thrown into the water and gone.
        const std::int32_t health = own.at(FIRES_AT).worms.at(1).health;
        CHECK(std::ranges::any_of(
            own, [health](const Seen& seen) { return seen.worms.size() < 2 || seen.worms.at(1).health < health; }));
        for (std::size_t step = 0; step < own.size(); ++step) {
            CAPTURE(step);
            REQUIRE((out[step].worms == own[step].worms));
            REQUIRE((out[step].projectiles == own[step].projectiles));
        }
    }
}

// SPDX-License-Identifier: GPL-3.0-or-later
// A simultaneous online match of several machines in one process, each a match
// that drives its own rounds, joined by in-memory wires that can hold their
// bytes back: no socket and no server.
#pragma once

#include <wh/assets/game_files/scheme.hh>
#include <wh/assets/game_files/wormhead_rules.hh>
#include <wh/controls/devices/devices.hh>
#include <wh/controls/profile/default_bindings.hh>
#include <wh/game/match/frame_clock.hh>
#include <wh/game/match/match.hh>
#include <wh/game/rounds/online_round.hh>
#include <wh/game/world/draw_backend.hh>
#include <wh/match_setup/online_request.hh>
#include <wh/protocol/lobby/messages.hh>
#include <wh/protocol/lobby/version_info.hh>
#include <wh/protocol/session/round_exchange.hh>
#include <wh/protocol/session/stream_link.hh>

#include <support/builtin_schemes_program.hh>
#include <support/installed_schemes.hh>
#include <support/synthetic_game.hh>
#include <support/synthetic_match.hh>

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <format>
#include <iterator>
#include <memory>
#include <optional>
#include <string_view>
#include <utility>
#include <vector>

namespace wh::game::test {

namespace lobby = wh::protocol::lobby;
namespace session = wh::protocol::session;

using wh::assets::SchemeOption;
using wh::controls::Devices;
using wh::game::FrameClock;
using wh::game::Match;
using wh::game::OnlineRound;
using wh::match_setup::OnlineChoices;
using wh::match_setup::OnlineTeam;
using wh::match_setup::test::SyntheticGame;

inline constexpr std::uint32_t SEED = 0x5A17;
inline constexpr std::int32_t LOGIC_VERSION = 500;
inline constexpr std::int32_t WIDTH = 320;
inline constexpr std::int32_t HEIGHT = 240;
inline constexpr std::uint64_t FRAME_MS = FrameClock::FRAME_MS;
inline constexpr std::string_view LIBRARY_MAP = "Arena";

inline OnlineTeam human_team(std::uint8_t player, std::uint8_t colour, std::string_view name) {
    constexpr std::size_t PLAYER = 0x00;
    constexpr std::size_t ALLIANCE = 0x01;
    constexpr std::size_t NAME = 0x03;
    constexpr std::size_t WORMS = 0x98;
    constexpr std::size_t TAKES_PART = 0x124;

    OnlineTeam selector{};
    selector[PLAYER] = player;
    selector[ALLIANCE] = colour;
    std::ranges::transform(name, std::next(selector.begin(), NAME),
                           [](char c) { return static_cast<std::uint8_t>(c); });
    selector[WORMS] = 2;
    selector[TAKES_PART] = 1;
    return selector;
}

struct RoundsRules {
    wh::assets::WormheadTurnEndPolicy turn_end = wh::assets::WormheadTurnEndPolicy::SETTLE;
    bool place_by_hand = false;
    std::uint8_t hot_seat_seconds = 0;
    std::uint8_t retreat_seconds = 0;
    wh::assets::WormheadTurnMode turn_mode = wh::assets::WormheadTurnMode::SIMULTANEOUS;
    // The player of each team; team n is player n's without it.
    std::vector<std::uint8_t> owners{};
    // A round of so many seconds that ends as its time does, rather than the
    // scheme's.
    std::optional<std::uint8_t> round_seconds{};
    // The scheme's sudden death once that time is over, rather than the round's
    // end.
    std::uint8_t sudden_death = 0;
    // Weapons without limit or delay, mines and oil drums, a crate of some
    // kind every turn, and worms with much energy that go on with their turn
    // when hurt.
    bool eventful = false;
    // The worms' sprites play as the game's do, so that a worm gets up again.
    bool worms_animated = false;
    // The machine that starts from another seed than the rest.
    std::optional<std::uint8_t> other_seed_slot{};
    // The seed the others start from.
    std::uint32_t seed = SEED;
    // The size of the picture a shown match is drawn at.
    std::int32_t width = WIDTH;
    std::int32_t height = HEIGHT;
    // The second team is the first one's ally.
    bool allies = false;
    std::optional<wh::assets::WormheadRisingWaterRule> rising_water{};
};

// The scheme's WORMHEAD rules for `rules`.
inline wh::assets::WormheadRules wormhead_rules_of(const RoundsRules& rules) {
    return {.turn_mode = rules.turn_mode, .turn_end = rules.turn_end, .rising_water = rules.rising_water};
}

inline void make_eventful(OnlineChoices& choices) {
    constexpr std::size_t WEAPON_BYTES = 4;
    constexpr std::size_t DELAY = 2;
    constexpr std::uint8_t UNLIMITED = 10;
    constexpr std::uint8_t MINES_AND_DRUMS = 5;
    constexpr std::uint8_t MOST_ENERGY = 250;
    constexpr std::uint8_t ONE_IN_THREE = 33;
    for (std::size_t weapon = 0; weapon < wh::assets::SCHEME_WEAPON_COUNT; ++weapon) {
        const std::size_t settings = wh::assets::SCHEME_WEAPONS_OFFSET + WEAPON_BYTES * weapon;
        choices.scheme.at(settings) = UNLIMITED;
        choices.scheme.at(settings + DELAY) = 0;
    }

    choices.scheme.at(std::to_underlying(SchemeOption::HAZARDOUS_OBJECTS)) = MINES_AND_DRUMS;
    choices.scheme.at(std::to_underlying(SchemeOption::INITIAL_WORM_ENERGY)) = MOST_ENERGY;
    for (const SchemeOption crates : {SchemeOption::WEAPON_CRATE_PROBABILITY, SchemeOption::HEALTH_CRATE_PROBABILITY,
                                      SchemeOption::UTILITY_CRATE_PROBABILITY}) {
        choices.scheme.at(std::to_underlying(crates)) = ONE_IN_THREE;
    }

    choices.scheme.at(wh::assets::SCHEME_EXTENDED_OFFSET +
                      std::to_underlying(wh::assets::ExtendedOption::LOSS_OF_CONTROL_DOESNT_END_TURN)) = 1;
}

inline OnlineChoices simultaneous_choices(std::size_t peer_count, std::uint8_t local_slot, std::uint8_t turn_seconds,
                                          std::size_t team_count, const RoundsRules& rules) {
    constexpr std::int32_t INTERMEDIATE = 2;

    OnlineChoices choices;
    const wh::assets::SchemeBody scheme = wh::assets::test::made_builtin_schemes().load(INTERMEDIATE);
    std::ranges::copy(scheme.bytes, choices.scheme.begin());
    choices.scheme.at(std::to_underlying(SchemeOption::HOT_SEAT_DELAY)) = rules.hot_seat_seconds;
    choices.scheme.at(std::to_underlying(SchemeOption::RETREAT_TIME)) = rules.retreat_seconds;
    choices.scheme.at(std::to_underlying(SchemeOption::TURN_TIME)) = turn_seconds;
    if (rules.place_by_hand) {
        choices.scheme.at(std::to_underlying(SchemeOption::MANUAL_WORM_PLACEMENT)) = 1;
    }
    if (rules.round_seconds) {
        // Negative: seconds, not minutes.
        choices.scheme.at(std::to_underlying(SchemeOption::ROUND_TIME)) =
            static_cast<std::uint8_t>(-*rules.round_seconds);
        choices.scheme.at(std::to_underlying(SchemeOption::SUDDEN_DEATH)) = rules.sudden_death;
    }
    if (rules.eventful) {
        make_eventful(choices);
    }
    choices.builtin_scheme = -1;

    const lobby::VersionBlob blob = lobby::encode_version_info({});
    for (std::size_t row = 0; row < peer_count; ++row) {
        auto& player = choices.players.at(row);
        const std::string nick = std::format("Player{}", row);
        std::ranges::transform(nick, std::next(player.begin(), lobby::row::NICK),
                               [](char c) { return static_cast<std::uint8_t>(c); });
        std::ranges::copy(blob, std::next(player.begin(), lobby::row::BLOB));
        player.at(lobby::row::PRESENT) = 1;
    }

    for (std::size_t team = 0; team < team_count; ++team) {
        const std::uint8_t owner = team < rules.owners.size() ? rules.owners[team] : static_cast<std::uint8_t>(team);
        const std::size_t colour = rules.allies && team == 1 ? std::size_t{0} : team;
        choices.teams.at(team) = human_team(owner, static_cast<std::uint8_t>(colour), std::format("Team{}", team));
    }

    choices.map_name = LIBRARY_MAP;
    choices.map_flag = wh::assets::named_map_cavern(LIBRARY_MAP);
    choices.seed = rules.other_seed_slot == local_slot ? rules.seed + 1 : rules.seed;
    choices.logic_version = LOGIC_VERSION;
    choices.from_wormnet = true;
    choices.local_slot = local_slot;
    choices.local_name = std::format("Player{}", local_slot);
    choices.wormhead_rules = wh::assets::write_wormhead_rules(wormhead_rules_of(rules)).value();
    return choices;
}

struct StreamWire {
    session::StreamLink host_end;
    session::StreamLink client_end;
    std::uint64_t delay_ms = 0;
    std::deque<std::pair<std::uint64_t, std::vector<std::uint8_t>>> to_client_queue;
    std::deque<std::pair<std::uint64_t, std::vector<std::uint8_t>>> to_host_queue;

    void pump(std::uint64_t now_ms = 0) {
        auto to_client = host_end.take_outgoing();
        if (!to_client.empty()) {
            if (delay_ms == 0) {
                client_end.push(to_client);
            } else {
                to_client_queue.emplace_back(now_ms + delay_ms, std::move(to_client));
            }
        }

        auto to_host = client_end.take_outgoing();
        if (!to_host.empty()) {
            if (delay_ms == 0) {
                host_end.push(to_host);
            } else {
                to_host_queue.emplace_back(now_ms + delay_ms, std::move(to_host));
            }
        }

        while (!to_client_queue.empty() && to_client_queue.front().first <= now_ms) {
            client_end.push(to_client_queue.front().second);
            to_client_queue.pop_front();
        }

        while (!to_host_queue.empty() && to_host_queue.front().first <= now_ms) {
            host_end.push(to_host_queue.front().second);
            to_host_queue.pop_front();
        }
    }
};

struct RoundsRig {
    explicit RoundsRig(std::size_t peer_count, std::uint8_t turn_seconds = 1,
                       std::optional<std::size_t> team_count = std::nullopt, bool show = true,
                       const RoundsRules& rules = {})
        : wires(peer_count - 1) {
        constexpr std::size_t TABLE_SIZE = 1840;
        constexpr std::uint8_t TABLE_BYTE = 18;
        std::vector<wh::match_setup::test::ArchiveRecord> sprites;
        if (rules.worms_animated) {
            sprites = wh::testing::animated_worm_sprites();
        } else if (rules.place_by_hand) {
            sprites.push_back(wh::testing::placement_sprite());
        }

        wh::testing::install_match_files(game, wh::testing::Sky::PAINTED, wh::testing::WindArrows::DRAWN, sprites);
        wh::testing::install_library_map(game, LIBRARY_MAP);
        game.write(wh::assets::imgholes_path(LIBRARY_MAP), std::vector<std::uint8_t>(TABLE_SIZE, TABLE_BYTE));

        const std::size_t teams = team_count.value_or(peer_count);
        const auto builtins = wh::testing::folder_builtin_schemes(game.folder().root());
        const auto bindings = wh::controls::default_bindings();
        for (std::size_t slot = 0; slot < peer_count; ++slot) {
            std::vector<session::Link*> links;
            if (slot == 0) {
                for (StreamWire& wire : wires) {
                    links.push_back(&wire.host_end);
                }
            } else {
                links.push_back(&wires.at(slot - 1).client_end);
            }

            auto match = Match::start_online(
                OnlineRound{.choices = simultaneous_choices(peer_count, static_cast<std::uint8_t>(slot), turn_seconds,
                                                            teams, rules),
                            .links = std::move(links),
                            .before = std::nullopt,
                            .rounds_before = 0},
                game.folder().root(), builtins, bindings);
            REQUIRE(match.has_value());
            match->set_backend(wh::game::DrawBackend::CPU);
            if (show) {
                REQUIRE(match->show(rules.width, rules.height, {}));
            }
            matches.push_back(std::make_unique<Match>(std::move(*match)));
        }
    }

    void pump(std::uint64_t now_ms = 0) {
        for (StreamWire& wire : wires) {
            wire.pump(now_ms);
        }
    }

    void step(std::size_t slot, std::uint64_t now_ms, Devices& devices) { matches.at(slot)->advance(now_ms, devices); }

    void step_all(std::uint64_t& now_ms, std::vector<Devices>& devices) {
        pump(now_ms);
        for (std::size_t slot = 0; slot < matches.size(); ++slot) {
            step(slot, now_ms, devices.at(slot));
        }
        pump(now_ms);
        now_ms += FRAME_MS;
    }

    SyntheticGame game;
    std::vector<StreamWire> wires;
    std::vector<std::unique_ptr<Match>> matches;
};

}  // namespace wh::game::test

// SPDX-License-Identifier: GPL-3.0-or-later
// An online match of two to four players with simultaneous turns on a made
// game folder: with Immediate turn end waiting at the gate before its first
// round, with Settle at its first step. The tests record a player's turn on a
// stage and play recordings out, both from that same match, and each team's
// controls go on from one round to the next as they do in a match. A player
// may leave while the others record.
#pragma once

#include <resources/match_resources.hh>
#include <rounds/online_play.hh>
#include <rounds/recording_stage.hh>
#include <rounds/round_input.hh>
#include <rounds/round_playback.hh>
#include <rounds/team_controls.hh>
#include <world/match_world.hh>

#include <wh/assets/game_files/scheme.hh>
#include <wh/assets/game_files/wormhead_rules.hh>
#include <wh/assets/text/language.hh>
#include <wh/controls/devices/devices.hh>
#include <wh/controls/events/key.hh>
#include <wh/controls/events/key_event.hh>
#include <wh/controls/profile/default_bindings.hh>
#include <wh/game/rounds/online_round.hh>
#include <wh/match_engine/engine.hh>
#include <wh/match_setup/online_request.hh>
#include <wh/protocol/lobby/messages.hh>
#include <wh/protocol/lobby/version_info.hh>
#include <wh/sim/match.hh>
#include <wh/sim/match/round_results.hh>
#include <wh/sim/messages/player_command.hh>
#include <wh/sim/state/round_gate.hh>
#include <wh/sim/state/worm.hh>

#include <support/builtin_schemes_program.hh>
#include <support/installed_schemes.hh>
#include <support/synthetic_game.hh>
#include <support/synthetic_match.hh>

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <format>
#include <iterator>
#include <memory>
#include <optional>
#include <string_view>
#include <utility>
#include <vector>

namespace wh::game::testing {

// What a player sees of a worm at one step.
struct WormSeen {
    std::uint32_t team = 0;
    std::int32_t x = 0;
    std::int32_t y = 0;
    std::int32_t facing = 0;
    std::uint32_t weapon = 0;
    std::int32_t shots = 0;
    std::uint32_t has_turn = 0;
    std::int32_t health = 0;

    friend bool operator==(const WormSeen&, const WormSeen&) = default;
};

inline std::vector<WormSeen> worms_seen(const sim::MatchState& match) {
    std::vector<WormSeen> seen;
    for (const auto& node : match.objects) {
        const auto* worm = std::get_if<sim::Worm>(&node.kind);
        if (node.removed || worm == nullptr) {
            continue;
        }

        const sim::TeamRecord& team = match.data.teams.teams.at(worm->block.team - 1);
        seen.push_back({.team = worm->block.team,
                        .x = worm->entity.block.x.raw(),
                        .y = worm->entity.block.y.raw(),
                        .facing = worm->block.facing,
                        .weapon = worm->block.weapon,
                        .shots = worm->block.shots,
                        .has_turn = worm->block.has_turn,
                        .health = team.worms.at(worm->block.slot - 1).health});
    }

    return seen;
}

inline std::vector<WormSeen> team_worms(const sim::MatchState& match, std::uint32_t team) {
    std::vector<WormSeen> seen = worms_seen(match);
    std::erase_if(seen, [team](const WormSeen& worm) { return worm.team != team; });
    return seen;
}

struct StageRules {
    std::uint8_t turn_seconds = 4;
    std::uint8_t retreat_seconds = 3;
    std::uint8_t hazards = 0;  // the scheme's mines and oil drums; 0 for none
    std::uint8_t weapon_crates = 0;  // how likely a turn brings one, in per cent
    // The round's time in seconds, and the scheme's sudden death once it is
    // over; without, the scheme's own.
    std::optional<std::uint8_t> round_seconds{};
    std::uint8_t sudden_death = 0;
    bool hurt_keeps_turn = false;
    bool retreat_on_timeout = false;  // a worm whose time runs out still has its retreat
    bool placed_by_hand = false;      // the players place their worms before the first turn
    bool utilities_stack = false;     // a turn uses one of each utility, one Double Time included
    bool allies = false;  // teams 1 and 2 play together against a third player
    // Teams 1 and 2 are the first player's, of one colour, and team 3 the
    // second player's.
    bool second_team = false;
    // With `allies`, a fourth player's team plays together with the first two.
    bool third_ally = false;
    // Three players, each on their own side.
    bool three_sides = false;
    assets::WormheadTurnEndPolicy turn_end = assets::WormheadTurnEndPolicy::IMMEDIATE;
};

class StageRig {
public:
    static constexpr std::uint32_t PLAYERS = 2;

    explicit StageRig(const StageRules& rules = {}) {
        constexpr std::size_t TABLE_SIZE = 1840;
        constexpr std::uint8_t TABLE_BYTE = 18;
        wh::testing::install_match_files(game_, wh::testing::Sky::PAINTED, wh::testing::WindArrows::DRAWN,
                                         wh::testing::animated_worm_sprites());
        wh::testing::install_library_map(game_, MAP);
        game_.write(assets::imgholes_path(MAP), std::vector<std::uint8_t>(TABLE_SIZE, TABLE_BYTE));

        const auto builtins = wh::testing::folder_builtin_schemes(game_.folder().root());
        auto launch = online_launch(
            OnlineRound{.choices = choices(rules), .links = {}, .before = std::nullopt, .rounds_before = 0}, builtins);
        REQUIRE(launch.has_value());
        match_setup::SetupTrace trace;
        auto set_up = set_up_online(*launch, game_.folder(), trace);
        REQUIRE(set_up.has_value());
        settings_ = set_up->built->settings;
        start_checksum_ = set_up->start_checksum;

        for (std::size_t slot = 0; slot < settings_.participant_count; ++slot) {
            peers_.present.at(slot) = true;
            peers_.playing.at(slot) = true;
        }

        match_engine::EngineOptions options;
        options.clock = no_time;
        match_engine::Engine before(std::move(set_up->built->state), start_checksum_, std::move(options));
        Nobody nobody(peers_);
        gated_ = sim::rounds_gated(before.match());
        for (int step = 0; gated_ && step < MOST_STEPS && !sim::round_waiting(before.match()); ++step) {
            before.frame(nobody);
        }
        before.set_live_input(nullptr);
        REQUIRE(sim::round_waiting(before.match()) == gated_);
        match_ = std::make_unique<sim::MatchState>(before.match());
        // The scheme's own utilities: a test gives the ones it wants.
        for (sim::AllianceInventory& inventory : match_->data.teams.inventories) {
            std::fill(std::next(inventory.counts.begin(), std::to_underlying(sim::Weapon::JET_PACK)),
                      inventory.counts.end(), 0);
        }

        auto resources =
            MatchResources::load(game_.folder(), assets::BASE_LANGUAGE, std::move(set_up->land_dat), settings_, WIDTH);
        REQUIRE(resources.has_value());
        resources_ = std::move(*resources);
        world_ =
            std::make_unique<MatchWorld>(*resources_, settings_, *match_, WIDTH, HEIGHT, MatchLook{}, DrawBackend::CPU);
    }

    // The match at the gate, for a test to arrange before anyone plays.
    [[nodiscard]] sim::MatchState& match() { return *match_; }

    // Gives every worm of `team` this much health.
    void set_health(std::uint32_t team, std::int32_t health) {
        for (sim::WormRecord& worm : match_->data.teams.teams.at(team - 1).worms) {
            worm.health = worm.health > 0 ? health : worm.health;
        }
    }

    // How high a worm that stands on the flat land is, in pixels.
    static constexpr std::int32_t STANDS_AT = 293;

    // Puts a worm over the flat land at `x`, in pixels. It keeps its height, and
    // falls from it, unless `y` is given.
    void put_worm(std::uint32_t team, std::uint32_t slot, std::int32_t x,
                  std::optional<std::int32_t> y = std::nullopt) {
        for (auto& node : match_->objects) {
            auto* const worm = std::get_if<sim::Worm>(&node.kind);
            if (worm != nullptr && worm->block.team == team && worm->block.slot == slot) {
                worm->entity.block.x = math::Fixed::from_int(x);
                if (y) {
                    worm->entity.block.y = math::Fixed::from_int(*y);
                }
            }
        }
    }

    // The turn of `team`, its player's team in the round, on a stage of the
    // player's own. Before each step
    // `play(step, devices, match)` works the devices; after it `watch(match)`
    // sees what the player sees. Under Immediate the recording ends with the
    // team's turn; under Settle it has `frames` steps.
    template <typename Play, typename Watch>
    RoundInput record(std::uint32_t team, const Play& play, const Watch& watch, int frames = MOST_STEPS) {
        auto real = std::make_unique<sim::MatchState>(*match_);
        real->settings.local_player = real->settings.roster.at(team - 1).player;
        // The stage records the player's round team, whichever `team` says.
        REQUIRE(sim::round_team(*real, real->settings.local_player) == team);
        // This machine's controls as the app's are: a panel of its own, the
        // pointer's buttons from the bindings.
        controls::MatchInput live_input(controls::ActionReader(controls::EdgeModel::WA, controls::default_bindings()));
        live_input.set_own_panel(true);
        live_input.set_mouse_bound(true);
        auto stage = RecordingStage::start(*real, settings_, start_checksum_, live_input, *resources_, *world_, nullptr,
                                           no_time, WIDTH, HEIGHT, peers_, &kept_);
        REQUIRE(stage.has_value());
        RecordingStage& own = **stage;
        controls::Devices devices;
        for (int step = 0; step < frames && !own.over(); ++step) {
            play(step, devices, std::as_const(own).match());
            own.begin_frame(devices, {.elapsed = math::Fixed::ONE_RAW});
            REQUIRE(own.step().steps == 1);
            watch(std::as_const(own).match());
        }
        REQUIRE((own.over() || !gated_));
        return {.team = static_cast<std::int32_t>(team), .frames = own.log()};
    }

    // Everybody's recordings played together until the round is over, or the
    // match.
    // `watch(match)` sees each step.
    template <typename Watch>
    void play_out(const RoundInputs& inputs, const Watch& watch) {
        TeamControls kept;
        static_cast<void>(played_out(inputs, watch, kept));
    }

    // The same without the players of the teams in `left`, who went away while
    // the others recorded. Returns the match as it is then.
    template <typename Watch>
    [[nodiscard]] std::unique_ptr<sim::MatchState> play_without(const std::vector<std::uint32_t>& left,
                                                                const RoundInputs& inputs, const Watch& watch) {
        TeamControls kept;
        return played_out(inputs, watch, kept, left);
    }

    // The same as `play_out`, and the match goes on from there: the next recordings are of
    // the next round. The players of the teams in `left` went away while
    // the others recorded, and have no recording.
    template <typename Watch>
    void play_on(const RoundInputs& inputs, const Watch& watch, const std::vector<std::uint32_t>& left = {}) {
        match_ = played_out(inputs, watch, kept_, left);
        REQUIRE(sim::round_waiting(*match_) == gated_);
        peers_ = without(left);
    }

private:
    // The players still there once the players of the teams in `left` are
    // gone.
    [[nodiscard]] sim::SessionPeers without(const std::vector<std::uint32_t>& left) const {
        sim::SessionPeers peers = peers_;
        for (const std::uint32_t team : left) {
            const auto player = static_cast<std::size_t>(settings_.roster.at(team - 1).player);
            peers.present.at(player) = false;
            peers.playing.at(player) = false;
        }

        return peers;
    }

    // `kept` takes what the play-out leaves of each team's controls.
    template <typename Watch>
    std::unique_ptr<sim::MatchState> played_out(const RoundInputs& inputs, const Watch& watch, TeamControls& kept,
                                                const std::vector<std::uint32_t>& left = {}) {
        RoundPlayback playback(*match_, inputs, 1, {.panel_line_height = resources_->panel_line_height()}, &kept_);
        // As the app starts a play-out without the players who left: they
        // are gone from the match, and their teams surrender.
        std::vector<std::int32_t> leavers;
        leavers.reserve(left.size());
        for (const std::uint32_t team : left) {
            leavers.push_back(static_cast<std::int32_t>(team));
        }
        playback.set_leavers(*match_, std::move(leavers));
        playback.set_peers(without(left), peers_);

        struct Listener final : sim::MatchObserver {
            void on_event(const sim::MatchEvent& event) noexcept override { playback->on_event(event); }

            RoundPlayback* playback = nullptr;
        } listener;

        listener.playback = &playback;
        match_engine::EngineOptions options;
        options.clock = no_time;
        options.observer = &listener;
        match_engine::Engine engine(sim::MatchState(*match_), start_checksum_, std::move(options));
        for (const std::uint32_t team : left) {
            sim::peer_left(engine.match(), settings_.roster.at(team - 1).player, sim::LeaveReason::LEFT);
        }
        // A decided match is played to its end, as the app does.
        const auto over = [&] {
            const sim::RoundEndQuery end = sim::round_end_query(engine.match());
            return engine.phase() != match_engine::EnginePhase::PLAYING ||
                   (!end.decided && !end.seen_over && playback.over(engine.match()));
        };
        for (int step = 0; step < MOST_STEPS && !over(); ++step) {
            REQUIRE(engine.frame(playback) == 1);
            watch(std::as_const(engine).match());
        }
        REQUIRE(over());
        engine.set_live_input(nullptr);
        playback.keep(kept);
        return std::make_unique<sim::MatchState>(engine.match());
    }

    static constexpr std::uint32_t SEED = 0xB4771E;
    static constexpr std::int32_t LOGIC_VERSION = 500;
    static constexpr std::int32_t WIDTH = 640;
    static constexpr std::int32_t HEIGHT = 480;
    static constexpr int MOST_STEPS = 4000;
    static constexpr std::string_view MAP = "Arena";

    // Nobody plays the steps before the first round.
    struct Nobody final : match_engine::LiveInput {
        explicit Nobody(const sim::SessionPeers& there) : present(there) {}

        std::vector<sim::Command> produce(const sim::MatchState& /*match*/) override { return {}; }

        sim::LocalInput keys(const sim::MatchState& /*match*/) override {
            sim::LocalInput input;
            input.peers = present;
            return input;
        }

        [[nodiscard]] sim::SessionPeers peers() const override { return present; }

        sim::SessionPeers present;
    };

    static std::uint64_t no_time() { return 0; }

    // Every weapon without limit or delay, two worms a team.
    static match_setup::OnlineChoices choices(const StageRules& rules) {
        namespace lobby = protocol::lobby;
        using assets::SchemeOption;
        constexpr std::int32_t INTERMEDIATE = 2;
        constexpr std::size_t WEAPON_BYTES = 4;
        constexpr std::size_t DELAY = 2;
        constexpr std::uint8_t UNLIMITED = 10;

        match_setup::OnlineChoices made;
        const assets::SchemeBody scheme = assets::test::made_builtin_schemes().load(INTERMEDIATE);
        std::ranges::copy(scheme.bytes, made.scheme.begin());
        const auto option = [&made](SchemeOption which) -> std::uint8_t& {
            return made.scheme.at(std::to_underlying(which));
        };
        option(SchemeOption::HOT_SEAT_DELAY) = 0;
        option(SchemeOption::TURN_TIME) = rules.turn_seconds;
        option(SchemeOption::RETREAT_TIME) = rules.retreat_seconds;
        option(SchemeOption::HAZARDOUS_OBJECTS) = rules.hazards;
        option(SchemeOption::WEAPON_CRATE_PROBABILITY) = rules.weapon_crates;
        option(SchemeOption::HEALTH_CRATE_PROBABILITY) = 0;
        option(SchemeOption::UTILITY_CRATE_PROBABILITY) = 0;
        if (rules.round_seconds) {
            // Negative: seconds, not minutes.
            option(SchemeOption::ROUND_TIME) = static_cast<std::uint8_t>(-*rules.round_seconds);
            option(SchemeOption::SUDDEN_DEATH) = rules.sudden_death;
        }
        option(SchemeOption::MANUAL_WORM_PLACEMENT) = rules.placed_by_hand ? 1 : 0;
        using assets::ExtendedOption;
        const auto extended = [&made](ExtendedOption which) -> std::uint8_t& {
            return made.scheme.at(assets::SCHEME_EXTENDED_OFFSET + std::to_underlying(which));
        };
        if (rules.hurt_keeps_turn) {
            extended(ExtendedOption::LOSS_OF_CONTROL_DOESNT_END_TURN) = 1;
        }
        if (rules.retreat_on_timeout) {
            extended(ExtendedOption::AUTOMATIC_END_TURN_RETREAT) = 1;
        }
        if (rules.utilities_stack) {
            extended(ExtendedOption::CONSERVE_INSTANT_UTILITIES) = 1;
            extended(ExtendedOption::DOUBLE_TIME_STACK_LIMIT) = 1;
        }
        for (std::size_t weapon = 0; weapon < assets::SCHEME_WEAPON_COUNT; ++weapon) {
            const std::size_t settings = assets::SCHEME_WEAPONS_OFFSET + WEAPON_BYTES * weapon;
            made.scheme.at(settings) = UNLIMITED;
            made.scheme.at(settings + DELAY) = 0;
        }
        made.builtin_scheme = -1;

        const lobby::VersionBlob blob = lobby::encode_version_info({});
        for (std::size_t row = 0; row < players_of(rules); ++row) {
            auto& player = made.players.at(row);
            const std::string nick = std::format("Player{}", row);
            std::ranges::transform(nick, std::next(player.begin(), lobby::row::NICK),
                                   [](char letter) { return static_cast<std::uint8_t>(letter); });
            std::ranges::copy(blob, std::next(player.begin(), lobby::row::BLOB));
            player.at(lobby::row::PRESENT) = 1;
        }

        const std::vector<TeamOwner> owners = team_owners(rules);
        for (std::size_t row = 0; row < owners.size(); ++row) {
            made.teams.at(row) = human_team(owners.at(row), std::format("Team{}", row));
        }

        made.map_name = MAP;
        made.map_flag = assets::named_map_cavern(MAP);
        made.seed = SEED;
        made.logic_version = LOGIC_VERSION;
        made.from_wormnet = true;
        made.local_slot = 0;
        made.local_name = "Player0";
        made.wormhead_rules = assets::write_wormhead_rules(
                                  {.turn_mode = assets::WormheadTurnMode::SIMULTANEOUS, .turn_end = rules.turn_end})
                                  .value();
        return made;
    }

    struct TeamOwner {
        std::uint8_t player = 0;
        std::uint8_t alliance = 0;
    };

    static std::size_t players_of(const StageRules& rules) {
        constexpr std::size_t THREE = 3;
        if (!rules.allies) {
            return rules.three_sides ? THREE : PLAYERS;
        }

        return rules.third_ally ? THREE + 1 : THREE;
    }

    // Each team's player and colour, in the teams' order.
    static std::vector<TeamOwner> team_owners(const StageRules& rules) {
        if (rules.second_team) {
            return {{.player = 0, .alliance = 0}, {.player = 0, .alliance = 0}, {.player = 1, .alliance = 1}};
        }
        if (rules.allies) {
            std::vector<TeamOwner> owners{
                {.player = 0, .alliance = 0}, {.player = 1, .alliance = 0}, {.player = 2, .alliance = 2}};
            if (rules.third_ally) {
                owners.push_back({.player = 3, .alliance = 0});
            }

            return owners;
        }

        if (rules.three_sides) {
            return {{.player = 0, .alliance = 0}, {.player = 1, .alliance = 1}, {.player = 2, .alliance = 2}};
        }

        return {{.player = 0, .alliance = 0}, {.player = 1, .alliance = 1}};
    }

    static match_setup::OnlineTeam human_team(TeamOwner owner, std::string_view name) {
        constexpr std::size_t PLAYER = 0x00;
        constexpr std::size_t ALLIANCE = 0x01;
        constexpr std::size_t NAME = 0x03;
        constexpr std::size_t WORMS = 0x98;
        constexpr std::size_t TAKES_PART = 0x124;

        match_setup::OnlineTeam selector{};
        selector[PLAYER] = owner.player;
        selector[ALLIANCE] = owner.alliance;
        std::ranges::transform(name, std::next(selector.begin(), NAME),
                               [](char letter) { return static_cast<std::uint8_t>(letter); });
        selector[WORMS] = 2;
        selector[TAKES_PART] = 1;
        return selector;
    }

    match_setup::test::SyntheticGame game_;
    sim::SettingsBlock settings_{};
    std::uint32_t start_checksum_ = 0;
    sim::SessionPeers peers_;
    bool gated_ = false;
    // What the last play-out the match went on from left of each team's
    // controls.
    TeamControls kept_;
    std::unique_ptr<sim::MatchState> match_;
    std::unique_ptr<MatchResources> resources_;
    std::unique_ptr<MatchWorld> world_;
};

inline void set_key(controls::Devices& devices, controls::Key which, bool down) {
    devices.apply(controls::KeyEvent{.key = which, .down = down});
}

// Goes through the weapons of `group`'s key until the team's worm holds
// `weapon`: a stroke every other step.
inline void pick_weapon(int step, controls::Devices& devices, const sim::MatchState& match, std::uint32_t team,
                        sim::Weapon weapon, controls::Key group) {
    const auto worms = team_worms(match, team);
    const bool in_hand = std::ranges::any_of(worms, [&](const WormSeen& worm) {
        return worm.has_turn != 0 && worm.weapon == static_cast<std::uint32_t>(weapon);
    });
    set_key(devices, group, !in_hand && step % 2 == 0);
}

}  // namespace wh::game::testing

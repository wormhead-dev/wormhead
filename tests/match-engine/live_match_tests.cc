// SPDX-License-Identifier: GPL-3.0-or-later
// The live engine's own work around the steps, on the start of a match the
// test sets up from a game folder it writes (two local teams of two worms):
// the timing report's arithmetic, the start's checksum and a sync point's
// going out as command 8, the replay's fade over the display's ticks, what a
// replay puts back, the round's end and the engine's menu.
#include <wh/match_engine/engine.hh>
#include <wh/match_engine/recording.hh>
#include <wh/sim/checksum/match_checksum.hh>
#include <wh/sim/match_observer.hh>
#include <wh/sim/messages/player_command.hh>
#include <wh/sim/messages/sync_command.hh>
#include <wh/sim/state/manager.hh>
#include <wh/sim/state/rules.hh>
#include <wh/sim/state/worm.hh>
#include <wh/sim/state/wormhead_rules.hh>

#include <support/synthetic_match.hh>

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <memory>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

using namespace wh::match_engine;
namespace sim = wh::sim;

namespace {

// No keys: no team's commands, no presses.
class NoInput final : public LiveInput {
public:
    std::vector<sim::Command> produce(const sim::MatchState& /*match*/) override { return {}; }

    sim::LocalInput keys(const sim::MatchState& /*match*/) override { return {}; }
};

struct Start {
    sim::MatchState state;
    std::uint32_t checksum = 0;
};

// An even rolling seed: the first team takes the first turn.
constexpr std::uint32_t FIRST_TEAM_OPENS = 0xDEADBEEE;

Start two_teams() {
    wh::testing::SyntheticMatch match({.rolling_seed = FIRST_TEAM_OPENS});
    return {.state = std::move(match.built->state), .checksum = match.start_checksum};
}

// The commands of every step, and a clock the test moves.
struct Run {
    std::uint64_t now = 5000;
    std::vector<std::vector<sim::Command>> steps;

    EngineOptions options() {
        EngineOptions options;
        options.clock = [this] { return now; };
        options.after_step = [this](const sim::MatchState& /*state*/, const TakenStep& taken) {
            steps.emplace_back(taken.commands.begin(), taken.commands.end());
        };
        return options;
    }
};

sim::Command report(std::uint32_t late) {
    return sim::Command{
        .id = sim::TimingReport::ID, .payload = {static_cast<std::int32_t>(0x02020202u + late), 30}, .size = 8};
}

// A chat line as wh-controls sends it: command 15, the sender, whose name it
// shows, whom it is for, then 284 bytes of text.
sim::Command chat_line(std::int32_t sender, std::int32_t target) {
    constexpr std::size_t WORDS = 296 / 4;
    std::vector<std::int32_t> payload(WORDS, 0);
    payload[0] = sender;
    payload[1] = sender;
    payload[2] = target;
    payload[3] = 0x6968;  // "hi"
    return sim::Command{.id = sim::MessageId::CHAT, .payload = std::move(payload), .size = 296};
}

// Frames until the first turn has started: a local team has a worm in play.
void until_turn(Engine& live, LiveInput& input) {
    for (int frame = 0; frame < 1000 && live.match().transient.active_teams.local == 0; ++frame) {
        live.frame(input);
    }

    REQUIRE(live.match().transient.active_teams.local > 0);
}

sim::Command expected_sync(std::uint32_t frame, std::uint32_t checksum) {
    return sim::Command{.id = sim::MessageId::SYNC_CHECKSUM,
                        .payload = {static_cast<std::int32_t>(frame), static_cast<std::int32_t>(checksum)},
                        .size = 8};
}

bool has(const std::vector<sim::Command>& commands, sim::MessageId id) {
    return std::ranges::any_of(commands, [id](const sim::Command& command) { return command.id == id; });
}

}  // namespace

TEST_CASE("each step ends with the frame, and the first frame's checksum is the start's", "[live]") {
    Start start = two_teams();
    Run run;
    NoInput input;
    Engine live(std::move(start.state), start.checksum, run.options());
    CHECK(live.frame(input) == 1);
    CHECK(live.sync_checksum() == start.checksum);
    CHECK_FALSE(live.sync_pending());
    REQUIRE(run.steps.size() == 1);
    CHECK(run.steps[0] == std::vector<sim::Command>{sim::Command{.id = sim::MessageId::FRAME}});
    CHECK(live.match().data.frame.frame == 1u);
}

TEST_CASE("the timing report goes out each 32 ticks of the clock and carries what was late", "[live]") {
    Start start = two_teams();
    Run run;
    NoInput input;
    Engine live(std::move(start.state), start.checksum, run.options());
    // The first report once a local team is in play only starts the clock.
    until_turn(live, input);
    live.frame(input);
    CHECK_FALSE(has(run.steps.back(), sim::TimingReport::ID));
    // Not yet half a second.
    run.now += 31;
    live.frame(input);
    CHECK_FALSE(has(run.steps.back(), sim::TimingReport::ID));
    // 36 ticks since the start: 4 late, which the next one makes up.
    run.now += 5;
    live.frame(input);
    CHECK(run.steps.back().front() == report(4));
    CHECK(live.timing_carry() == 4);
    run.now += 28;
    live.frame(input);
    CHECK(run.steps.back().front() == report(0));
    // 0xFE late or more: the whole seconds go in the high word, and nothing
    // is carried.
    run.now += 32 + 300;
    live.frame(input);
    CHECK(run.steps.back().front() == report((5u << 16) + 254));
    CHECK(live.timing_carry() == 0);
    run.now += 32;
    live.frame(input);
    CHECK(run.steps.back().front() == report(0));
}

TEST_CASE("with no local team in play the timing report stops, and starts over after", "[live]") {
    Start start = two_teams();
    Run run;
    NoInput input;
    Engine live(std::move(start.state), start.checksum, run.options());
    until_turn(live, input);
    live.frame(input);
    run.now += 100;
    live.frame(input);
    CHECK(has(run.steps.back(), sim::TimingReport::ID));
    // No local team: nothing, and the clock starts over once there is one.
    const std::int32_t local = std::exchange(live.match().transient.active_teams.local, 0);
    run.now += 100;
    live.frame(input);
    CHECK_FALSE(has(run.steps.back(), sim::TimingReport::ID));
    live.match().transient.active_teams.local = local;
    run.now += 100;
    live.frame(input);
    CHECK_FALSE(has(run.steps.back(), sim::TimingReport::ID));
    run.now += 32;
    live.frame(input);
    CHECK(run.steps.back().front() == report(0));
}

namespace {

// The step after which the turn is ready for its snapshot (TurnSync::ready,
// which the manager sets once the turn is over).
void take_sync_point(Engine& live, LiveInput& input) {
    live.match().transient.sync.ready = 1;
    REQUIRE(live.frame(input) == 1);
    REQUIRE(sim::took_sync_point(live.match()));
}

}  // namespace

TEST_CASE("an engine frame with no keys given takes the step of a match no one plays here", "[live]") {
    Start start = two_teams();
    Run run;
    Engine live(std::move(start.state), start.checksum, run.options());
    CHECK(live.frame().outcome == FrameOutcome::STEPPED);
    CHECK(run.steps.size() == 1);

    // Keys given once are the source's from then on, and set_live_input
    // replaces or clears that pointer.
    NoInput input;
    CHECK(live.frame(input) == 1U);
    CHECK(std::get<LiveSource>(live.source()).input == &input);
    CHECK(live.frame().steps == 1U);
    live.set_live_input(nullptr);
    CHECK(std::get<LiveSource>(live.source()).input == nullptr);
    CHECK(live.frame().outcome == FrameOutcome::STEPPED);
    live.set_live_input(&input);
    CHECK(std::get<LiveSource>(live.source()).input == &input);
    CHECK(run.steps.size() == 4);

    // On a non-live, non-network source, set_live_input leaves it unchanged.
    Start other = two_teams();
    Engine replay(std::move(other.state), other.checksum, {}, ReplaySteps({}));
    replay.set_live_input(&input);
    CHECK(std::holds_alternative<ReplaySteps>(replay.source()));
}

TEST_CASE("a sync point's checksum goes out with the next step", "[live]") {
    Start start = two_teams();
    Run run;
    NoInput input;
    Engine live(std::move(start.state), start.checksum, run.options());
    until_turn(live, input);
    take_sync_point(live, input);
    const std::uint32_t frame = live.match().data.frame.frame;
    const std::uint32_t checksum = sim::match_checksum(live.match());
    CHECK(live.sync_pending());
    CHECK(live.sync_checksum() == checksum);
    live.frame(input);
    CHECK(run.steps.back().front() == expected_sync(frame, checksum));
    CHECK_FALSE(live.sync_pending());
}

TEST_CASE("the turn's replay fades out, reloads the snapshot and plays the turn's log again", "[live]") {
    Start start = two_teams();
    Run run;
    NoInput input;
    std::size_t reloads = 0;
    EngineOptions options = run.options();
    options.after_reload = [&](const sim::MatchState& /*state*/) { ++reloads; };
    Engine live(std::move(start.state), start.checksum, options);
    until_turn(live, input);

    for (int tick = 0; tick < 20; ++tick) {
        live.display_tick();
    }

    REQUIRE(live.replay_fade() == 0);
    take_sync_point(live, input);
    const std::uint32_t snapshot_frame = live.match().data.frame.frame;
    const std::uint32_t snapshot_checksum = sim::match_checksum(live.match());

    for (int frame = 0; frame < 10; ++frame) {
        live.frame(input);
    }

    const std::size_t played = run.steps.size() - 10;
    const std::uint32_t asked_at = live.match().data.frame.frame;
    // The turn is over and asks for its replay at the next sync point.
    live.match().transient.sync.snapshot_taken = 0;
    live.match().transient.sync.replay_requested = 1;
    live.frame(input);
    CHECK(live.reload_due());
    const auto logged =
        static_cast<std::size_t>(std::ranges::count(live.match().transient.replay_log.entries, sim::MessageId::FRAME,
                                                    [](const sim::LoggedCommand& entry) { return entry.command.id; }));
    // Each step while the snapshot was kept.
    CHECK(logged == 10);
    // The screen fades to black first; no step meanwhile.
    CHECK(live.frame(input) == 0);
    int ticks = 0;
    while (live.frame(input) == 0 && ticks < 100) {
        live.display_tick();
        ++ticks;
    }

    CHECK(ticks == 17);
    CHECK(live.replay_fade() == 0x10000);
    // The frame count counts the tick the fade ended, not the 16 before it.
    CHECK(live.frame_count_offset() == -16);
    CHECK(reloads == 1);
    CHECK(live.replaying());
    CHECK(live.replay_armed_frame() == asked_at + 1);
    // The reload put the snapshot back, and its first step played the log's
    // first frame.
    CHECK(live.match().data.frame.frame == snapshot_frame + 1);
    // The engine's own commands are not logged: the replay's step has the
    // frame alone.
    CHECK(run.steps[played] == std::vector<sim::Command>{expected_sync(snapshot_frame, snapshot_checksum),
                                                         sim::Command{.id = sim::MessageId::FRAME}});
    CHECK(run.steps.back() == std::vector<sim::Command>{sim::Command{.id = sim::MessageId::FRAME}});
    // The replay's own fade: it waits for the screen to lighten again.
    CHECK(live.frame(input) == 0);

    for (int tick = 0; tick < 20; ++tick) {
        live.display_tick();
    }

    std::size_t steps = 1;
    while (live.replaying() && steps < 100) {
        steps += live.frame(input);
    }

    // The sync point ends the replay once the log is played.
    CHECK(steps == logged);
    CHECK(live.match().data.frame.frame == snapshot_frame + logged);
}

namespace {

// What happens to the landscape between the snapshot and the replay's ask.
enum class Edit : std::uint8_t {
    NONE,
    LANDSCAPE,  // it changes
    FULL,       // its undo fills up
};

struct ReplayingOptions {
    Edit edit = Edit::NONE;
    // The engine tells of its display ticks.
    bool told_of_ticks = false;
    bool records = false;
    // The match is one by WORMHEAD's own rules: a turn ends at once.
    bool turns_end_at_once = false;
    // The standings are at a swap as the snapshot is taken.
    bool standings_move = false;
};

// A match whose turn has kept its snapshot and played `steps` more steps,
// and then asks for its replay: the screen faded, the snapshot reloaded and
// the replay's first step played.
struct Replaying {
    Run run;
    NoInput input;
    std::size_t reloads = 0;
    std::size_t ticks_told = 0;
    std::uint32_t snapshot_frame = 0;
    sim::Landscape snapshot_landscape;
    // The standings as the snapshot was taken, as the replay was asked for, and
    // as it starts.
    sim::Standings snapshot_standings;
    sim::Standings last_standings;
    sim::Standings replay_standings;
    std::unique_ptr<Engine> live;

    explicit Replaying(int steps, const ReplayingOptions& set_up = {}) {
        Start start = two_teams();
        if (set_up.turns_end_at_once) {
            start.state.settings.logic_version = sim::WORMHEAD_LOGIC_VERSION;
            start.state.wormhead_rules = sim::WormheadRules{.turn_end = sim::WormheadTurnEndPolicy::IMMEDIATE};
        }

        EngineOptions options = run.options();
        options.after_reload = [this](const sim::MatchState& state) {
            ++reloads;
            replay_standings = state.transient.standings;
        };
        options.records = set_up.records;
        if (set_up.told_of_ticks) {
            options.display_tick = [this](const sim::MatchState& /*state*/) { ++ticks_told; };
        }

        live = std::make_unique<Engine>(std::move(start.state), start.checksum, options);
        until_turn(*live, input);
        if (set_up.standings_move) {
            live->match().transient.standings.alliances.swap_index = 0;
        }

        take_sync_point(*live, input);
        snapshot_frame = live->match().data.frame.frame;
        snapshot_landscape = live->match().landscape;
        snapshot_standings = live->match().transient.standings;

        for (int frame = 0; frame < steps; ++frame) {
            live->frame(input);
        }

        if (set_up.edit == Edit::LANDSCAPE) {
            ++live->match().landscape.clip_right;
        }

        if (set_up.edit == Edit::FULL) {
            live->match().terrain_undo.full = true;
        }

        live->match().transient.sync.snapshot_taken = 0;
        live->match().transient.sync.replay_requested = 1;
        live->frame(input);
        last_standings = live->match().transient.standings;

        for (int tick = 0; live->frame(input) == 0 && tick < 100; ++tick) {
            live->display_tick();
        }

        for (int tick = 0; tick < 20; ++tick) {
            live->display_tick();
        }
    }
};

}  // namespace

TEST_CASE("R during the replay plays it again from its start, without the fade", "[live]") {
    Replaying replay(10);
    Engine& live = *replay.live;

    for (int frame = 0; frame < 4; ++frame) {
        REQUIRE(live.frame(replay.input) == 1);
    }

    REQUIRE(live.match().data.frame.frame == replay.snapshot_frame + 5);
    live.replay_again();
    CHECK(live.frame(replay.input) == 1);
    CHECK(replay.reloads == 2);
    CHECK(live.match().data.frame.frame == replay.snapshot_frame + 1);
    CHECK(live.replay_fade() == 0);
    std::size_t steps = 1;
    while (live.replaying() && steps < 100) {
        steps += live.frame(replay.input);
    }

    CHECK(steps == 10);
    CHECK(live.unported().empty());
}

TEST_CASE("Space in the replay plays it fast: 51 steps an engine frame at most, each more after a display tick",
          "[live]") {
    const bool told_of_ticks = GENERATE(true, false);
    Replaying replay(80, {.told_of_ticks = told_of_ticks, .records = true});
    Engine& live = *replay.live;
    // The match up to the replay.
    static_cast<void>(live.take_recorded());
    REQUIRE(live.frame(replay.input) == 1);
    REQUIRE(live.match().terrain_undo.armed);
    const std::size_t told = replay.ticks_told;
    live.match().transient.sync.replay_slowdown_over = 1;
    CHECK(live.frame(replay.input) == 51);
    CHECK(replay.ticks_told - told == (told_of_ticks ? 50U : 0U));
    // Space gives up the landscape's undo, and the replay records nothing.
    CHECK_FALSE(live.match().terrain_undo.armed);
    CHECK(live.take_recorded().empty());
}

TEST_CASE("a replay puts back the landscape the snapshot kept, and arms the undo again", "[live]") {
    Replaying replay(3, {.edit = Edit::LANDSCAPE});
    CHECK(replay.reloads == 1);
    CHECK(replay.live->match().landscape == replay.snapshot_landscape);
    CHECK(replay.live->match().terrain_undo.armed);
    CHECK_FALSE(replay.live->match().terrain_undo.full);
    CHECK(replay.live->unported().empty());
}

TEST_CASE("a full undo plays no replay", "[live]") {
    Replaying replay(3, {.edit = Edit::FULL});
    CHECK(replay.reloads == 0);
    CHECK_FALSE(replay.live->replaying());
    CHECK_FALSE(replay.live->reload_due());
    CHECK(replay.live->match().data.frame.frame > replay.snapshot_frame + 4);
}

TEST_CASE("R once the replay's undo is full does not play it again", "[live]") {
    Replaying replay(10);
    Engine& live = *replay.live;

    for (int frame = 0; frame < 4; ++frame) {
        REQUIRE(live.frame(replay.input) == 1);
    }

    live.match().terrain_undo.full = true;
    live.replay_again();
    CHECK(live.frame(replay.input) == 1);
    CHECK(replay.reloads == 1);
    CHECK(live.replaying());
    CHECK(live.match().data.frame.frame == replay.snapshot_frame + 6);
}

TEST_CASE("an undo given up puts nothing back, and is armed with the landscape as it is", "[live]") {
    Replaying replay(10);
    Engine& live = *replay.live;
    live.match().terrain_undo = {};
    ++live.match().landscape.clip_right;
    const sim::Landscape changed = live.match().landscape;
    live.replay_again();
    CHECK(live.frame(replay.input) == 1);
    CHECK(replay.reloads == 2);
    CHECK(live.match().landscape == changed);
    CHECK(live.match().terrain_undo.armed);
}

TEST_CASE("a replay leaves the standings as they are, but goes back to them where turns end at once", "[live]") {
    constexpr int SWAPPED = 20;
    const bool turns_end_at_once = GENERATE(false, true);
    CAPTURE(turns_end_at_once);
    const Replaying replay(SWAPPED, {.turns_end_at_once = turns_end_at_once, .standings_move = true});
    REQUIRE(replay.reloads == 1);
    REQUIRE(replay.snapshot_standings.alliances.swap_index == 0);
    REQUIRE_FALSE(replay.last_standings == replay.snapshot_standings);
    CHECK(replay.replay_standings == (turns_end_at_once ? replay.snapshot_standings : replay.last_standings));
    CHECK(replay.live->unported().empty());
}

TEST_CASE("where turns end at once R puts the landscape back though the undo was given up", "[live]") {
    Replaying replay(10, {.edit = Edit::LANDSCAPE, .turns_end_at_once = true});
    Engine& live = *replay.live;
    CHECK(live.match().landscape == replay.snapshot_landscape);
    CHECK(live.match().terrain_undo.armed);
    live.match().terrain_undo = {};
    ++live.match().landscape.clip_right;
    live.replay_again();
    CHECK(live.frame(replay.input) == 1);
    CHECK(replay.reloads == 2);
    CHECK(live.match().data.frame.frame == replay.snapshot_frame + 1);
    CHECK(live.match().landscape == replay.snapshot_landscape);
    CHECK(live.match().terrain_undo.armed);
}

TEST_CASE("R with no snapshot kept is noted, and the match goes on", "[live]") {
    Start start = two_teams();
    Run run;
    NoInput input;
    Engine live(std::move(start.state), start.checksum, run.options());
    live.replay_again();
    CHECK(live.frame(input) == 1);
    CHECK_FALSE(live.replaying());
    CHECK(live.match().data.frame.frame == 1u);
    REQUIRE(live.unported().size() == 1);
    CHECK(live.unported().front().contains("no snapshot"));
}

TEST_CASE("a clock that went back reports 255", "[live]") {
    Start start = two_teams();
    Run run;
    NoInput input;
    Engine live(std::move(start.state), start.checksum, run.options());
    until_turn(live, input);
    live.frame(input);
    run.now -= 10;
    live.frame(input);
    CHECK(run.steps.back().front() == report(255));
}

TEST_CASE("the replay's fade lightens over the display's ticks", "[live]") {
    Start start = two_teams();
    Engine live(std::move(start.state), start.checksum);
    CHECK(live.replay_fade() == 0x10000);
    live.display_tick();
    CHECK(live.replay_fade() == 0x10000 - 3932);

    for (int tick = 0; tick < 20; ++tick) {
        live.display_tick();
    }

    CHECK(live.replay_fade() == 0);
}

TEST_CASE("once the round is over the engine fades and stops", "[live]") {
    Start start = two_teams();
    Run run;
    NoInput input;
    Engine live(std::move(start.state), start.checksum, run.options());
    live.frame(input);
    CHECK(live.phase() == EnginePhase::PLAYING);
    CHECK(live.results().end_state == sim::EndState::PLAYING);
    auto* const root = live.match().objects.find(live.match().objects.root());
    REQUIRE(root != nullptr);
    std::get<sim::Manager>(root->kind).turn.round_over = 1;
    CHECK(live.frame(input) == 1);
    CHECK(live.phase() == EnginePhase::FADING);
    // The results' end state is the engine's once the manager saw the round over.
    CHECK(live.results().end_state == sim::EndState::ROUND_OVER);
    CHECK(live.round_end_fade() == 1310);
    int frames = 0;
    while (live.phase() == EnginePhase::FADING && frames < 100) {
        CHECK(live.frame(input) == 1);
        ++frames;
    }

    // 1310 a frame reaches 1.0 at the 51st; the engine stops the frame after.
    CHECK(frames == 51);
    CHECK(live.phase() == EnginePhase::STOPPED);
    const std::size_t steps = run.steps.size();
    CHECK(live.frame(input) == 0);
    CHECK(run.steps.size() == steps);
}

namespace {

sim::Manager& manager_of(Engine& live) {
    auto* const root = live.match().objects.find(live.match().objects.root());
    REQUIRE(root != nullptr);
    return std::get<sim::Manager>(root->kind);
}

}  // namespace

TEST_CASE("the engine's menu holds the steps while it is open", "[live][menu]") {
    Start start = two_teams();
    Run run;
    NoInput input;
    Engine live(std::move(start.state), start.checksum, run.options());
    live.frame(input);
    CHECK(live.menu() == EngineMenu::CLOSED);
    REQUIRE(live.open_menu());
    CHECK(live.menu() == EngineMenu::MAIN);
    const std::uint32_t frame = live.match().data.frame.frame;
    CHECK(live.frame(input) == 0);
    CHECK(live.match().data.frame.frame == frame);
    // A choice asks to be confirmed; Escape goes back, then closes it.
    live.confirm_menu();
    CHECK(live.menu() == EngineMenu::CONFIRM);
    CHECK(live.open_menu());
    CHECK(live.menu() == EngineMenu::CONFIRM);
    live.close_menu();
    CHECK(live.menu() == EngineMenu::MAIN);
    live.close_menu();
    CHECK(live.menu() == EngineMenu::CLOSED);
    live.confirm_menu();
    CHECK(live.menu() == EngineMenu::CLOSED);
    CHECK(live.frame(input) == 1);
}

TEST_CASE("the menu stays shut while a replay is due and once the round is over or decided", "[live][menu]") {
    Start start = two_teams();
    Run run;
    NoInput input;
    Engine live(std::move(start.state), start.checksum, run.options());
    live.frame(input);
    CHECK(live.menu_allowed());
    SECTION("a replay due") {
        live.replay_again();
        CHECK_FALSE(live.menu_allowed());
        CHECK_FALSE(live.open_menu());
    }

    SECTION("a replay playing") {
        live.match().transient.sync.replaying = 1;
        CHECK_FALSE(live.open_menu());
    }

    SECTION("the round decided, and the menu open closes on the next displayed frame") {
        REQUIRE(live.open_menu());
        live.menu_frame();
        CHECK(live.menu() == EngineMenu::MAIN);
        live.match().data.random.game_state = sim::GameState::OVER;
        CHECK_FALSE(live.menu_allowed());
        live.menu_frame();
        CHECK(live.menu() == EngineMenu::CLOSED);
    }

    SECTION("the round over") {
        manager_of(live).turn.round_over = 1;
        CHECK_FALSE(live.open_menu());
        CHECK(live.menu_choices() == MenuChoices{});
    }

    SECTION("the round ended") {
        REQUIRE(live.quit_round());
        CHECK_FALSE(live.open_menu());
    }
}

TEST_CASE("the menu's choices follow the scheme and sudden death", "[live][menu]") {
    Start start = two_teams();
    Run run;
    NoInput input;
    Engine live(std::move(start.state), start.checksum, run.options());
    live.frame(input);
    CHECK(live.menu_choices() == MenuChoices{.sudden_death = true, .draw = true});
    sim::Settings& settings = live.match().settings;
    settings.menu_without_draw = true;
    CHECK(live.menu_choices() == MenuChoices{.sudden_death = true, .draw = false});
    CHECK_FALSE(live.draw_round());
    settings.menu_without_draw = false;
    settings.menu_without_sudden_death = true;
    CHECK(live.menu_choices() == MenuChoices{.sudden_death = false, .draw = true});
    CHECK_FALSE(live.force_sudden_death());
    settings.menu_without_sudden_death = false;
    settings.no_team_draw_after_delay = true;
    CHECK_FALSE(live.menu_choices().sudden_death);
    settings.no_team_draw_after_delay = false;
    // Once sudden death is on, neither is offered.
    manager_of(live).turn.sudden_death_turns = 1;
    CHECK(live.menu_choices() == MenuChoices{});
}

TEST_CASE("forcing sudden death sends command 58 after the sync point's checksum, before the timing report",
          "[live][menu]") {
    Start start = two_teams();
    Run run;
    NoInput input;
    EngineOptions options = run.options();
    options.records = true;
    Engine live(std::move(start.state), start.checksum, std::move(options));
    until_turn(live, input);
    live.frame(input);
    take_sync_point(live, input);
    REQUIRE(live.open_menu());
    REQUIRE(live.force_sudden_death());
    CHECK(live.menu() == EngineMenu::CLOSED);
    // Once asked for, not offered again, and the round can't be drawn.
    CHECK(live.menu_choices() == MenuChoices{});
    CHECK_FALSE(live.draw_round());
    run.now += 100;
    static_cast<void>(live.take_recorded());
    live.frame(input);
    const std::vector<sim::Command>& commands = run.steps.back();
    REQUIRE(commands.size() >= 4);
    CHECK(commands[0].id == sim::MessageId::SYNC_CHECKSUM);
    CHECK(commands[1] == sim::Command{.id = sim::MessageId::SUDDEN_DEATH});
    CHECK(commands[2].id == sim::TimingReport::ID);
    // The manager takes it: no more round time, sudden death next turn.
    const sim::ManagerTurnBlock& turn = manager_of(live).turn;
    CHECK(turn.round_time_left_ms == 0);
    CHECK(turn.sudden_death_turns == 1);
    CHECK(live.menu_choices() == MenuChoices{});
    // The recording keeps it, after the checksum.
    const std::vector<sim::Command> recorded = live.take_recorded();
    REQUIRE(recorded.size() >= 2);
    CHECK(recorded[0].id == sim::MessageId::SYNC_CHECKSUM);
    CHECK(has(recorded, sim::MessageId::SUDDEN_DEATH));
    // Only once.
    live.frame(input);
    CHECK_FALSE(has(run.steps.back(), sim::MessageId::SUDDEN_DEATH));
}

TEST_CASE("the menu's draw and quit end the round in their own states", "[live][menu]") {
    const auto [state, choose] =
        GENERATE(table<sim::EndState, bool>({{sim::EndState::DRAW, true}, {sim::EndState::QUIT, false}}));
    CAPTURE(state);
    Start start = two_teams();
    Run run;
    NoInput input;
    EngineOptions options = run.options();
    options.records = true;
    Engine live(std::move(start.state), start.checksum, std::move(options));
    live.frame(input);
    REQUIRE(live.open_menu());
    live.confirm_menu();
    REQUIRE((choose ? live.draw_round() : live.quit_round()));
    CHECK(live.menu() == EngineMenu::CLOSED);
    CHECK(live.phase() == EnginePhase::FADING);
    CHECK(live.round_end_fade() == 0);
    CHECK(live.results().end_state == state);
    // Neither ends it twice, and the manager's own end does not take over.
    CHECK_FALSE(live.draw_round());
    CHECK_FALSE(live.quit_round());
    manager_of(live).turn.round_over = 1;
    int frames = 0;
    while (live.phase() != EnginePhase::STOPPED && frames < 100) {
        // No step once the choice is made.
        CHECK(live.frame(input) == 0);
        ++frames;
    }

    CHECK(frames == 52);
    CHECK(live.results().end_state == state);
    static_cast<void>(live.take_recorded());
    live.finish();
    CHECK(live.take_recorded() ==
          std::vector<sim::Command>{
              sim::Command{.id = sim::MessageId::MATCH_END, .payload = {std::to_underlying(state), 0}, .size = 8}});
}

TEST_CASE("the open chat line holds a recorded match's steps, not an unrecorded one's", "[live]") {
    const bool records = GENERATE(true, false);
    CAPTURE(records);
    Start start = two_teams();
    Run run;
    NoInput input;
    EngineOptions options = run.options();
    options.records = records;
    Engine live(std::move(start.state), start.checksum, std::move(options));
    CHECK(live.frame(input) == 1);
    live.hold_for_chat(true);
    CHECK(live.frame(input) == (records ? 0U : 1U));
    live.hold_for_chat(false);
    CHECK(live.frame(input) == 1);
}

TEST_CASE("the chat line's lines join the recording before the next step's commands", "[live]") {
    Start start = two_teams();
    Run run;
    NoInput input;
    EngineOptions options = run.options();
    options.records = true;
    Engine live(std::move(start.state), start.checksum, std::move(options));
    live.frame(input);
    static_cast<void>(live.take_recorded());
    const std::int32_t local = live.match().settings.local_player;
    const std::int32_t other = local + 1;
    const sim::Command everyone = chat_line(local, -1);
    const sim::Command group = chat_line(other, 18);
    const sim::Command to_us = chat_line(other, local);
    const sim::Command elsewhere = chat_line(other, other + 1);
    const sim::Command after_stop = chat_line(local, -1);
    live.chat(std::vector<sim::Command>{everyone, group, elsewhere, to_us, report(0), after_stop});
    live.frame(input);
    const std::vector<sim::Command> recorded = live.take_recorded();
    // A line between two others is left out; the dispatch stops at the
    // first command that is not a line.
    REQUIRE(recorded.size() > 3);
    CHECK(recorded[0] == everyone);
    CHECK(recorded[1] == group);
    CHECK(recorded[2] == to_us);
    CHECK(recorded[3].id != sim::MessageId::CHAT);
    CHECK(std::ranges::count(recorded, sim::MessageId::CHAT, &sim::Command::id) == 3);
    // Every line dispatched is shown, the one between two others too.
    CHECK(live.take_heard_lines() == std::vector<sim::Command>{everyone, group, elsewhere, to_us});
    CHECK(live.records());
    // Nothing joins an unrecorded match's queue, though it shows the line.
    Start again = two_teams();
    Run quiet;
    Engine unrecorded(std::move(again.state), again.checksum, quiet.options());
    CHECK_FALSE(unrecorded.records());
    unrecorded.chat(std::vector<sim::Command>{everyone});
    CHECK(unrecorded.take_recorded().empty());
    CHECK(unrecorded.take_heard_lines() == std::vector<sim::Command>{everyone});
}

TEST_CASE("a minimised window takes no step until it is shown again", "[live]") {
    Start start = two_teams();
    Run run;
    NoInput input;
    Engine live(std::move(start.state), start.checksum, run.options());
    CHECK(live.frame(input) == 1);
    const std::uint32_t frame = live.match().data.frame.frame;
    live.suspend_display(true);

    for (int frames = 0; frames < 3; ++frames) {
        CHECK(live.frame(input) == 0);
    }

    CHECK(live.match().data.frame.frame == frame);
    live.suspend_display(false);
    CHECK(live.frame(input) == 1);
    CHECK(live.match().data.frame.frame == frame + 1);
}

TEST_CASE("the step that keeps the turn's snapshot says so, and only that one", "[live]") {
    Start start = two_teams();
    Run run;
    NoInput input;
    std::vector<bool> snapshots;
    EngineOptions options = run.options();
    options.after_step = [&snapshots](const sim::MatchState& /*state*/, const TakenStep& taken) {
        snapshots.push_back(taken.snapshot);
    };
    Engine live(std::move(start.state), start.checksum, std::move(options));
    until_turn(live, input);
    snapshots.clear();
    take_sync_point(live, input);
    live.frame(input);
    CHECK(snapshots == std::vector<bool>{true, false});
}

namespace {

// The keys of NoInput, and the commands and placement queries a test gives.
class GivenInput final : public LiveInput {
public:
    std::vector<sim::Command> produce(const sim::MatchState& /*match*/) override { return commands; }

    sim::LocalInput keys(const sim::MatchState& /*match*/) override { return {}; }

    std::vector<sim::PlacementProbe> probes() override {
        ++asked;
        return placements;
    }

    std::vector<sim::Command> commands;
    std::vector<sim::PlacementProbe> placements;
    int asked = 0;
};

sim::ObjectId first_worm(const sim::MatchState& match) {
    const auto found = std::ranges::find_if(
        match.objects, [](const auto& node) { return std::holds_alternative<sim::Worm>(node.kind); });
    REQUIRE(found != match.objects.end());
    return found->id;
}

}  // namespace

TEST_CASE("our own line to another player is recorded, a line past the groups is not, and a replay records none",
          "[live]") {
    Start start = two_teams();
    Run run;
    NoInput input;
    EngineOptions options = run.options();
    options.records = true;
    Engine live(std::move(start.state), start.checksum, std::move(options));
    live.frame(input);
    static_cast<void>(live.take_recorded());
    const std::int32_t local = live.match().settings.local_player;
    const std::int32_t other = local + 1;
    const sim::Command ours = chat_line(local, other);
    const sim::Command past_groups = chat_line(other, 22);
    live.chat(std::vector<sim::Command>{ours, past_groups});
    CHECK(live.take_recorded() == std::vector<sim::Command>{ours});
    // The turn's replay plays lines the recording already has.
    live.match().transient.sync.replaying = 1;
    live.chat(std::vector<sim::Command>{ours});
    CHECK(live.take_recorded().empty());
}

TEST_CASE("the input's placement queries are asked of the match before the step", "[live]") {
    Start start = two_teams();
    Start same = two_teams();
    Run run;
    GivenInput input;
    Engine live(std::move(start.state), start.checksum, run.options());
    input.placements = {sim::PlacementProbe{
        .worm = first_worm(live.match()), .x = wh::math::Fixed::from_int(100), .y = wh::math::Fixed::from_int(50)}};
    // The same query asked by hand before the same step.
    Run by_hand;
    NoInput none;
    Engine asked(std::move(same.state), same.checksum, by_hand.options());
    static_cast<void>(sim::probe_placement(asked.match(), input.placements.front()));
    CHECK(live.frame(input) == 1);
    CHECK(asked.frame(none) == 1);
    CHECK(input.asked == 1);
    CHECK(sim::match_checksum(live.match()) == sim::match_checksum(asked.match()));
    CHECK(live.match().transient.collision_cache == asked.match().transient.collision_cache);
}

TEST_CASE("a step that leaves commands for the next is noted once", "[live]") {
    Start start = two_teams();
    Run run;
    GivenInput input;
    Engine live(std::move(start.state), start.checksum, run.options());
    live.frame(input);
    // A played peer's report about player 0 ends the step, in a match of
    // one player.
    live.match().settings.plays_recording = true;
    live.match().settings.participant_count = 1;
    input.commands = {sim::Command{.id = sim::MessageId::BLOB, .payload = {0, 0x12, 2}, .size = 12}};
    CHECK(live.frame(input) == 1);
    CHECK(live.frame(input) == 1);
    REQUIRE(live.unported().size() == 1);
    CHECK(live.unported().front().contains("leaves commands"));
}

TEST_CASE("without tick messages the steps hear of no display tick", "[live]") {
    Start start = two_teams();
    std::vector<std::int32_t> ticks;
    EngineOptions options;
    options.tick_messages = false;
    options.after_step = [&ticks](const sim::MatchState& /*state*/, const TakenStep& taken) {
        ticks.push_back(taken.input.display_ticks);
    };
    NoInput input;
    Engine live(std::move(start.state), start.checksum, std::move(options));
    live.display_tick();
    live.display_tick();
    live.frame(input);
    CHECK(ticks == std::vector<std::int32_t>{0});
}

TEST_CASE("with a fixed count of display ticks every step hears that count, whatever the display did", "[live]") {
    const auto heard_by_steps = [](bool tick_messages) {
        Start start = two_teams();
        std::vector<std::int32_t> ticks;
        EngineOptions options;
        options.tick_messages = tick_messages;
        options.fixed_display_ticks = 3;
        options.after_step = [&ticks](const sim::MatchState& /*state*/, const TakenStep& taken) {
            ticks.push_back(taken.input.display_ticks);
        };
        NoInput input;
        Engine live(std::move(start.state), start.checksum, std::move(options));
        // A step after no tick of the display, one after two, and one more.
        live.frame(input);
        live.display_tick();
        live.display_tick();
        live.frame(input);
        live.frame(input);
        return ticks;
    };
    CHECK(heard_by_steps(true) == std::vector<std::int32_t>{3, 3, 3});
    // Without tick messages the steps hear of none, fixed or not.
    CHECK(heard_by_steps(false) == std::vector<std::int32_t>{0, 0, 0});
}

TEST_CASE("an observer hears the commands the engine keeps, the deliveries and the events", "[live]") {
    struct Heard final : sim::MatchObserver {
        std::size_t pushed_commands = 0;
        std::size_t deliveries = 0;
        std::size_t events = 0;

        void pushed(const sim::Command& /*command*/) noexcept override { ++pushed_commands; }

        void delivered(sim::ObjectId /*target*/, const sim::Message& /*message*/) noexcept override { ++deliveries; }

        void on_event(const sim::MatchEvent& /*event*/) noexcept override { ++events; }
    } heard;

    Start start = two_teams();
    Run run;
    NoInput input;
    EngineOptions options = run.options();
    options.observer = &heard;
    Engine live(std::move(start.state), start.checksum, options);
    until_turn(live, input);
    CHECK(heard.pushed_commands >= run.steps.size());
    CHECK(heard.deliveries > 0);
    CHECK(heard.events > 0);
}

TEST_CASE("a match steps with no one told of its steps", "[live]") {
    Start start = two_teams();
    NoInput input;
    Engine live(std::move(start.state), start.checksum);
    const Engine& seen = live;
    // A displayed frame that ran no engine frame leaves nothing late.
    live.display_frame(0);
    CHECK(live.frame(input) == 1);
    CHECK(seen.match().data.frame.frame == 1u);
}

TEST_CASE("a snapshot that no longer reads back is noted, and the match goes on", "[live]") {
    Start start = two_teams();
    Run run;
    NoInput input;
    Engine live(std::move(start.state), start.checksum, run.options());
    until_turn(live, input);
    take_sync_point(live, input);
    // A logic version before the stream's first: the kept image does not read.
    live.match().settings.logic_version = sim::FIRST_STREAM_VERSION - 1;
    live.replay_again();
    CHECK(live.frame(input) == 1);
    CHECK_FALSE(live.replaying());
    REQUIRE(live.unported().size() == 1);
    CHECK(live.unported().front().contains("does not read back"));
}

TEST_CASE("a replay's log that ends inside a step plays what is left as a step of its own", "[live]") {
    Replaying replay(3);
    Engine& live = *replay.live;
    std::vector<sim::LoggedCommand>& entries = live.match().transient.replay_log.entries;
    REQUIRE_FALSE(entries.empty());
    const sim::Command leftover{.id = sim::MessageId::CONTROL_SPACER};
    entries.push_back(sim::LoggedCommand{.offset = entries.back().offset + 4, .command = leftover});

    for (int frame = 0; frame < 4 && live.replaying(); ++frame) {
        live.frame(replay.input);
    }

    CHECK(std::ranges::count(replay.run.steps, std::vector<sim::Command>{leftover}) == 1);
}

TEST_CASE("the menu shut stays shut, and sudden death is not forced while the menu may not open", "[live][menu]") {
    Start start = two_teams();
    Run run;
    NoInput input;
    Engine live(std::move(start.state), start.checksum, run.options());
    live.frame(input);
    live.menu_frame();
    CHECK(live.menu() == EngineMenu::CLOSED);
    live.replay_again();
    CHECK_FALSE(live.force_sudden_death());
}

TEST_CASE("an unrecorded match's end records nothing", "[live]") {
    Start start = two_teams();
    Run run;
    NoInput input;
    Engine live(std::move(start.state), start.checksum, run.options());
    live.frame(input);
    live.finish();
    CHECK(live.take_recorded().empty());
}

TEST_CASE("displayed frames that ran more than one engine frame go into the next timing report", "[live]") {
    Start start = two_teams();
    Run run;
    NoInput input;
    Engine live(std::move(start.state), start.checksum, run.options());
    until_turn(live, input);
    live.frame(input);
    live.display_frame(3);
    live.display_frame(1);
    run.now += 32;
    live.frame(input);
    // Two engine frames past the first, in the report's second byte.
    CHECK(run.steps.back().front() == report(2U << 8));
    run.now += 32;
    live.frame(input);
    CHECK(run.steps.back().front() == report(0));

    // The count wraps as WA.exe's 32-bit field does: 2^31 frames past the
    // first leave none in the report's bytes.
    live.display_frame(std::numeric_limits<std::int32_t>::max());
    live.display_frame(3);
    run.now += 32;
    live.frame(input);
    CHECK(run.steps.back().front() == report(0));
}

TEST_CASE("a recorded match's start carries the module report after command 9, from this machine's player", "[live]") {
    Start start = two_teams();
    Run run;
    NoInput input;
    EngineOptions options = run.options();
    options.records = true;
    options.module_report = {6, 1, 2, 3, 4, 5};
    Engine live(std::move(start.state), start.checksum, std::move(options));
    live.frame(input);
    const std::vector<sim::Command> recorded = live.take_recorded();
    REQUIRE(recorded.size() >= 2);
    CHECK(recorded[0].id == sim::MessageId::START_CHECKSUM);
    // {player, length, the bytes}, rounded up to whole words.
    const std::int32_t local = live.match().settings.local_player;
    CHECK(recorded[1] ==
          sim::Command{.id = sim::MessageId::BLOB, .payload = {local, 6, 0x03020106, 0x0504}, .size = 14});
}

TEST_CASE("a player who is gone leaves the match and its recording at the same step", "[live]") {
    constexpr std::int32_t GONE = 1;
    const sim::Command left{
        .id = sim::MessageId::PLAYER_LEFT, .payload = {GONE, std::to_underlying(sim::LeaveReason::LEFT)}, .size = 8};
    const bool started = GENERATE(false, true);
    CAPTURE(started);
    Start start = two_teams();
    Run run;
    NoInput input;
    EngineOptions options = run.options();
    options.records = true;
    options.module_report = {1, 2, 3, 4};
    Engine live(std::move(start.state), start.checksum, std::move(options));
    live.match().transient.presence.in_match.at(GONE) = 1;
    if (started) {
        live.frame(input);
        static_cast<void>(live.take_recorded());
    }

    live.player_left(GONE, sim::LeaveReason::LEFT);
    CHECK(live.match().transient.presence.in_match.at(GONE) == 0);
    live.frame(input);
    const std::vector<sim::Command> recorded = live.take_recorded();
    if (started) {
        CHECK(recorded == std::vector<sim::Command>{left, sim::Command{.id = sim::MessageId::FRAME}});
    } else {
        // The recording opens with the start's checksum all the same, once.
        REQUIRE(recorded.size() == 4);
        CHECK(recorded[0] == sim::Command{.id = sim::MessageId::START_CHECKSUM,
                                          .payload = {static_cast<std::int32_t>(start.checksum)},
                                          .size = 4});
        CHECK(recorded[1].id == sim::MessageId::BLOB);
        CHECK(recorded[2] == left);
        CHECK(recorded[3] == sim::Command{.id = sim::MessageId::FRAME});
    }

    // An unrecorded match hears of it alone.
    Start again = two_teams();
    Run quiet;
    Engine unrecorded(std::move(again.state), again.checksum, quiet.options());
    unrecorded.match().transient.presence.in_match.at(GONE) = 1;
    unrecorded.player_left(GONE, sim::LeaveReason::LEFT);
    CHECK(unrecorded.match().transient.presence.in_match.at(GONE) == 0);
    unrecorded.frame(input);
    CHECK(unrecorded.take_recorded().empty());
}

TEST_CASE("a recording says whose match had another checksum, and the match plays on", "[live]") {
    constexpr std::int32_t OTHER = 1;
    constexpr std::uint32_t THEIRS = 0xFEDCBA98;
    Start start = two_teams();
    Run run;
    NoInput input;
    EngineOptions options = run.options();
    options.records = true;
    Engine live(std::move(start.state), start.checksum, std::move(options));
    live.checksum_disagreed(OTHER, THEIRS);
    CHECK(sim::match_checksum(live.match()) == start.checksum);
    CHECK(live.frame(input) == 1);
    const std::vector<sim::Command> recorded = live.take_recorded();
    REQUIRE(recorded.size() == 3);
    CHECK(recorded[0].id == sim::MessageId::START_CHECKSUM);
    CHECK(recorded[1] == sim::Command{.id = sim::MessageId::CHECKSUM_DISAGREED,
                                      .payload = {static_cast<std::int32_t>(THEIRS), OTHER},
                                      .size = 8});
    CHECK(recorded[2].id == sim::MessageId::FRAME);
}

TEST_CASE("a module report keeps the first 1024 bytes a blob carries", "[live]") {
    constexpr std::size_t MOST_BYTES = 1024;
    Start start = two_teams();
    const std::int32_t logic_version = start.state.settings.logic_version;
    Run run;
    NoInput input;
    EngineOptions options = run.options();
    options.records = true;
    options.module_report.assign(MOST_BYTES + 76, std::uint8_t{0xAB});
    Engine live(std::move(start.state), start.checksum, std::move(options));
    live.frame(input);
    const std::vector<sim::Command> recorded = live.take_recorded();
    REQUIRE(recorded.size() >= 2);
    CHECK(recorded[1].id == sim::MessageId::BLOB);
    CHECK(recorded[1].payload.at(1) == static_cast<std::int32_t>(MOST_BYTES));
    CHECK(recorded[1].size == static_cast<std::int32_t>(MOST_BYTES) + 8);
    CHECK(recorded[1].payload.size() == (MOST_BYTES + 8) / 4);
    CHECK(live.unported() == std::vector<std::string_view>{"a report past a blob's 1024 bytes"});
    CHECK(encode_recording(recorded, recording_stream(logic_version)).has_value());
}

TEST_CASE("R with the turn's snapshot kept reloads it at the next frame, with no one told", "[live]") {
    Start start = two_teams();
    Run run;
    NoInput input;
    std::vector<bool> reloaded;
    EngineOptions options = run.options();
    options.after_step = [&reloaded](const sim::MatchState& /*state*/, const TakenStep& taken) {
        reloaded.push_back(taken.reloaded);
    };
    Engine live(std::move(start.state), start.checksum, std::move(options));
    until_turn(live, input);
    take_sync_point(live, input);
    live.frame(input);
    reloaded.clear();
    live.replay_again();
    CHECK(live.frame(input) == 1);
    CHECK(reloaded == std::vector<bool>{true});
    CHECK(live.unported().empty());
}

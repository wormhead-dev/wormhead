// SPDX-License-Identifier: GPL-3.0-or-later
// wh::match_engine::ReplayChecks on commands made by hand, on a match that
// holds no more than its manager: the checks need no recorded match to be
// told apart.
#include <wh/match_engine/engine_options.hh>
#include <wh/match_engine/replay_checks.hh>
#include <wh/match_engine/step_feed.hh>
#include <wh/protocol/commands.hh>
#include <wh/protocol/wagame.hh>
#include <wh/sim/checksum/match_checksum.hh>
#include <wh/sim/command.hh>
#include <wh/sim/state/manager.hh>
#include <wh/sim/state/match_state.hh>

#include <catch2/catch_test_macros.hpp>

#include <array>
#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <memory>
#include <optional>
#include <tuple>
#include <vector>

namespace commands = wh::protocol::commands;
using wh::match_engine::Divergence;
using wh::match_engine::FedCommand;
using wh::match_engine::ReplayChecks;
using wh::match_engine::TakenStep;
using wh::sim::MatchState;

namespace {

constexpr std::uint32_t START = 0x1234ABCD;
constexpr std::uint32_t OTHER = 0x0BADF00D;
constexpr std::size_t OFFSET = 40;

FedCommand fed(commands::Id id, std::initializer_list<std::uint32_t> words, bool again = false) {
    FedCommand made{.offset = OFFSET, .command = {}, .again = again};
    made.command.id = id;
    std::size_t index = 0;
    for (const std::uint32_t word : words) {
        made.command.payload.set_word(index++, static_cast<std::int32_t>(word));
    }

    made.command.payload_size = static_cast<std::uint32_t>(4 * words.size());
    return made;
}

FedCommand blob(std::uint8_t early) {
    FedCommand made = fed(commands::Id::BLOB, {0, 0, 0});
    made.command.payload.bytes()[8] = early;
    return made;
}

// A match played from a recording of WA.exe's newest container format.
std::unique_ptr<MatchState> played() {
    auto match = std::make_unique<MatchState>();
    match->settings.container_format = wh::protocol::wagame::NEWEST_FORMAT;
    return match;
}

// A match in its frame 0, played by two teams.
std::unique_ptr<MatchState> first_frame(bool peers = false) {
    auto match = played();
    match->settings.participant_count = 2;
    match->settings.peers = peers;
    return match;
}

// A match whose last step took a sync point.
std::unique_ptr<MatchState> synced_match() {
    auto match = played();
    match->objects.add_root(wh::sim::Manager{});
    match->data.frame.frame = 7;
    match->transient.sync.snapshot_taken = 1;
    match->transient.sync.snapshot_frame = 7;
    return match;
}

// The match's next step, which takes a sync point in `frame`.
void take_sync_point(MatchState& match, ReplayChecks& checks, std::uint32_t frame) {
    match.data.frame.frame = frame;
    match.transient.sync.snapshot_taken = 1;
    match.transient.sync.snapshot_frame = frame;
    checks.stepped(match, {});
}

// The match's next step, which takes none.
void take_plain_step(MatchState& match, ReplayChecks& checks, std::uint32_t frame) {
    match.data.frame.frame = frame;
    match.transient.sync.snapshot_taken = 0;
    checks.stepped(match, {});
}

}  // namespace

TEST_CASE("a command 9 with the start's checksum is the start checked", "[replay-checks]") {
    const auto match = played();
    ReplayChecks checks(START);
    CHECK(checks.heard(*match, std::array{fed(commands::Id::START_CHECKSUM, {START})}));
    CHECK(checks.start_checked());
    CHECK_FALSE(checks.start_disputed());
    CHECK_FALSE(checks.divergence());
}

TEST_CASE("a start that differs is the divergence, and nothing is checked after it", "[replay-checks]") {
    const auto match = played();
    ReplayChecks checks(START);
    CHECK_FALSE(checks.heard(*match, std::array{fed(commands::Id::START_CHECKSUM, {OTHER})}));
    const Divergence first{.kind = Divergence::Kind::START_CHECKSUM,
                           .step = 0,
                           .recorded = OTHER,
                           .ours = START,
                           .command_offset = OFFSET};
    CHECK(checks.divergence() == std::optional(first));

    checks.stepped(*match, {});
    CHECK_FALSE(checks.heard(
        *match, std::array{fed(commands::Id::START_CHECKSUM, {START}), fed(commands::Id::SYNC_CHECKSUM, {0, OTHER})}));
    CHECK(checks.divergence() == std::optional(first));
    CHECK_FALSE(checks.start_checked());
    CHECK(checks.steps() == 1);
}

TEST_CASE("a command 107 with this start after a command 9 that differs: the match's machines disagreed",
          "[replay-checks]") {
    const auto match = played();
    ReplayChecks checks(START);
    CHECK(checks.heard(*match, std::array{fed(commands::Id::START_CHECKSUM, {OTHER}),
                                          fed(commands::Id::CHECKSUM_DISAGREED, {START})}));
    CHECK(checks.start_disputed());
    CHECK_FALSE(checks.start_checked());
    CHECK_FALSE(checks.divergence());
}

TEST_CASE("a command 107 after a start that matched changes nothing", "[replay-checks]") {
    const auto match = played();
    ReplayChecks checks(START);
    CHECK(checks.heard(*match, std::array{fed(commands::Id::START_CHECKSUM, {START}),
                                          fed(commands::Id::CHECKSUM_DISAGREED, {START})}));
    CHECK(checks.start_checked());
    CHECK_FALSE(checks.start_disputed());
}

TEST_CASE("a command 107 with another checksum leaves the start's divergence", "[replay-checks]") {
    const auto match = played();
    ReplayChecks checks(START);
    CHECK_FALSE(checks.heard(*match, std::array{fed(commands::Id::START_CHECKSUM, {OTHER}),
                                                fed(commands::Id::CHECKSUM_DISAGREED, {OTHER})}));
    CHECK_FALSE(checks.start_disputed());
    CHECK(checks.divergence().transform([](const Divergence& parted) { return parted.kind; }) ==
          std::optional(Divergence::Kind::START_CHECKSUM));
}

TEST_CASE("the landscape's art adds its part to the start and to each sync point", "[replay-checks]") {
    constexpr std::uint32_t ART = 5;

    const auto start = first_frame();
    const auto match = synced_match();
    ReplayChecks checks(START, [] { return ART; });
    CHECK(checks.heard(*start, std::array{fed(commands::Id::START_CHECKSUM, {START + ART})}));
    CHECK(checks.start_checked());

    checks.stepped(*match, {});
    const std::uint32_t sync = wh::sim::match_checksum(*match) + ART;
    CHECK(checks.heard(*match, std::array{fed(commands::Id::SYNC_CHECKSUM, {7, sync})}));
    CHECK(checks.sync_checks() == 1);
}

TEST_CASE("a command 8 is checked against the last sync point's checksum, once", "[replay-checks]") {
    const auto match = synced_match();
    const std::uint32_t sync = wh::sim::match_checksum(*match);

    SECTION("in its frame") {
        ReplayChecks checks(START);
        checks.stepped(*match, {});
        CHECK(checks.heard(*match, std::array{fed(commands::Id::SYNC_CHECKSUM, {7, sync})}));
        CHECK(checks.sync_checks() == 1);

        // The sync point's check is made: another, a peer's say, is
        // spurious and compared with nothing.
        CHECK(checks.heard(*match, std::array{fed(commands::Id::SYNC_CHECKSUM, {7, OTHER})}));
        CHECK(checks.spurious_checks() == 1);
        CHECK(checks.sync_checks() == 1);
        CHECK_FALSE(checks.divergence());
    }

    SECTION("with another checksum") {
        ReplayChecks checks(START);
        checks.stepped(*match, {});
        CHECK_FALSE(checks.heard(*match, std::array{fed(commands::Id::SYNC_CHECKSUM, {7, sync + 1})}));
        CHECK(checks.divergence() == std::optional(Divergence{.kind = Divergence::Kind::SYNC_CHECKSUM,
                                                              .step = 1,
                                                              .recorded = sync + 1,
                                                              .ours = sync,
                                                              .command_offset = OFFSET}));
        CHECK(checks.sync_checks() == 0);
    }

    SECTION("not for another frame, which takes the check that was due") {
        ReplayChecks checks(START);
        checks.stepped(*match, {});
        CHECK(checks.heard(*match, std::array{fed(commands::Id::SYNC_CHECKSUM, {6, OTHER})}));
        CHECK(checks.other_frame_checks() == 1);
        CHECK(checks.sync_checks() == 0);
        // The frame goes on with no check missing.
        CHECK(checks.heard(*match, std::array{fed(commands::Id::FRAME_END, {})}));
        CHECK_FALSE(checks.divergence());

        // Another frame's with no check due is spurious.
        CHECK(checks.heard(*match, std::array{fed(commands::Id::SYNC_CHECKSUM, {5, OTHER})}));
        CHECK(checks.spurious_checks() == 1);
        // So is this frame's, which the check for another frame took.
        CHECK(checks.heard(*match, std::array{fed(commands::Id::SYNC_CHECKSUM, {7, sync})}));
        CHECK(checks.spurious_checks() == 2);
        CHECK(checks.sync_checks() == 0);
        CHECK(checks.other_frame_checks() == 1);
        CHECK_FALSE(checks.divergence());
    }

    SECTION("with peers and a team of theirs in play") {
        match->settings.peers = true;
        match->transient.active_teams.with_player = 1;
        ReplayChecks checks(START);
        checks.stepped(*match, {});
        CHECK(checks.heard(*match, std::array{fed(commands::Id::SYNC_CHECKSUM, {7, sync})}));
        CHECK(checks.sync_checks() == 1);
    }

    SECTION("not with peers and no team of theirs in play") {
        match->settings.peers = true;
        ReplayChecks checks(START);
        checks.stepped(*match, {});
        CHECK(checks.heard(*match, std::array{fed(commands::Id::SYNC_CHECKSUM, {7, OTHER})}));
        CHECK(checks.sync_checks() == 0);
        CHECK_FALSE(checks.divergence());
    }
}

TEST_CASE("a command 9 after frame 0 or with no check due is noted, not compared", "[replay-checks]") {
    const auto match = synced_match();
    ReplayChecks checks(START);
    // Nothing is due before the first sync point after frame 0.
    CHECK(checks.heard(*match, std::array{fed(commands::Id::START_CHECKSUM, {OTHER})}));
    CHECK(checks.spurious_checks() == 1);

    // A sync point's check is due: the command 9 takes it, for frame 0.
    checks.stepped(*match, {});
    CHECK(checks.heard(*match, std::array{fed(commands::Id::START_CHECKSUM, {OTHER})}));
    CHECK(checks.other_frame_checks() == 1);
    CHECK(checks.heard(*match, std::array{fed(commands::Id::FRAME_END, {})}));
    CHECK_FALSE(checks.start_checked());
    CHECK_FALSE(checks.divergence());
}

TEST_CASE("a recording's start is checked from the format that checks it, and not with peers from 13 on",
          "[replay-checks]") {
    constexpr std::uint16_t UNCHECKED = 8;
    constexpr std::uint16_t CHECKED = 9;
    constexpr std::uint16_t PEERS_UNCHECKED = 13;

    for (const auto& [format, peers, checked] :
         {std::tuple{UNCHECKED, false, false}, std::tuple{CHECKED, false, true}, std::tuple{CHECKED, true, true},
          std::tuple{PEERS_UNCHECKED, true, false}, std::tuple{PEERS_UNCHECKED, false, true}}) {
        INFO(format << (peers ? " with peers" : ""));
        const auto match = first_frame(peers);
        match->settings.container_format = format;
        ReplayChecks checks(START);
        // A frame command first is a start skipped where it is checked.
        CHECK(checks.heard(*match, std::array{fed(commands::Id::FRAME_END, {})}));
        CHECK(checks.missing_checks() == (checked ? 1U : 0U));
        if (checked) {
            continue;
        }

        CHECK(checks.heard(*match, std::array{fed(commands::Id::START_CHECKSUM, {OTHER})}));
        CHECK_FALSE(checks.start_checked());
        CHECK_FALSE(checks.divergence());
    }
}

TEST_CASE("a command before command 9 in frame 0 skips the start's check, but for a few", "[replay-checks]") {
    const auto match = first_frame();

    const auto skips = [&match](const FedCommand& first) {
        ReplayChecks checks(START);
        CHECK(checks.heard(*match, std::array{first, fed(commands::Id::START_CHECKSUM, {START})}));
        // Late or not, the start's checksum is compared.
        CHECK(checks.start_checked());
        CHECK(checks.late_checks() == checks.missing_checks());
        return checks.missing_checks() == 1;
    };

    CHECK_FALSE(skips(fed(commands::Id::LOADING_PERCENT, {})));
    CHECK_FALSE(skips(fed(commands::Id::CHAT, {})));
    CHECK_FALSE(skips(fed(commands::Id::TEAM_CONTROL, {})));
    for (const std::uint32_t report : {1U, 0xFFFFFFFFU, 2U, 5U}) {
        CHECK_FALSE(skips(fed(commands::Id::TEAM_STATUS, {0, report})));
    }

    CHECK(skips(fed(commands::Id::TEAM_STATUS, {0, 3})));
    CHECK(skips(fed(commands::Id::TIMING_REPORT, {})));
    CHECK(skips(blob(1)));
}

TEST_CASE("a start checksum missing when it is due is counted, and the recording plays on", "[replay-checks]") {
    const auto match = first_frame();
    match->objects.add_root(wh::sim::Manager{});
    ReplayChecks checks(START);
    CHECK(checks.heard(*match, std::array{fed(commands::Id::FRAME_END, {})}));
    CHECK(checks.missing_checks() == 1);
    CHECK_FALSE(checks.start_checked());
    CHECK_FALSE(checks.divergence());

    SECTION("one that never comes: the sync points are still checked") {
        take_sync_point(*match, checks, 7);
        const std::uint32_t sync = wh::sim::match_checksum(*match);
        CHECK(checks.heard(*match, std::array{fed(commands::Id::SYNC_CHECKSUM, {7, sync})}));
        CHECK(checks.sync_checks() == 1);
        CHECK(checks.late_checks() == 0);
        CHECK_FALSE(checks.start_checked());
    }

    SECTION("a late one that is equal, with a sync point's check due, which it leaves due") {
        take_sync_point(*match, checks, 7);
        const std::uint32_t sync = wh::sim::match_checksum(*match);
        CHECK(checks.heard(*match, std::array{fed(commands::Id::START_CHECKSUM, {START}),
                                              fed(commands::Id::SYNC_CHECKSUM, {7, sync})}));
        CHECK(checks.start_checked());
        CHECK(checks.late_checks() == 1);
        CHECK(checks.sync_checks() == 1);

        // Another is one with none due.
        CHECK(checks.heard(*match, std::array{fed(commands::Id::START_CHECKSUM, {OTHER})}));
        CHECK(checks.spurious_checks() == 1);
    }

    SECTION("a late one that differs is the divergence") {
        take_plain_step(*match, checks, 1);
        CHECK_FALSE(checks.heard(*match, std::array{fed(commands::Id::START_CHECKSUM, {OTHER})}));
        CHECK(checks.divergence() == std::optional(Divergence{.kind = Divergence::Kind::START_CHECKSUM,
                                                              .step = 1,
                                                              .recorded = OTHER,
                                                              .ours = START,
                                                              .command_offset = OFFSET}));
        CHECK(checks.late_checks() == 0);
    }
}

TEST_CASE("a start's check still due after frame 0 is missing at the first command outside the set",
          "[replay-checks]") {
    const auto match = first_frame();
    ReplayChecks checks(START);
    CHECK(checks.heard(*match, std::array{fed(commands::Id::LOADING_PERCENT, {})}));
    take_plain_step(*match, checks, 1);
    CHECK(checks.heard(*match, std::array{fed(commands::Id::FRAME_END, {})}));
    CHECK(checks.missing_checks() == 1);
    CHECK_FALSE(checks.heard(*match, std::array{fed(commands::Id::START_CHECKSUM, {OTHER})}));
    CHECK(checks.divergence().transform([](const Divergence& parted) { return parted.kind; }) ==
          std::optional(Divergence::Kind::START_CHECKSUM));
}

TEST_CASE("each step of frame 0 makes the start's check due again, unless an instant replay shows", "[replay-checks]") {
    const auto match = first_frame();

    SECTION("a step of its own") {
        ReplayChecks checks(START);
        CHECK(checks.heard(*match, std::array{fed(commands::Id::START_CHECKSUM, {START})}));
        // Handed again in the same step, it is not due again.
        CHECK(checks.heard(
            *match, std::array{fed(commands::Id::START_CHECKSUM, {START}, true), fed(commands::Id::FRAME_END, {})}));
        // The next step of frame 0, after a played peer's report ended this
        // one: the frame command handed again skips the start's check, which
        // was made and is not missing.
        checks.stepped(*match, {});
        CHECK(checks.heard(*match, std::array{fed(commands::Id::FRAME_END, {}, true)}));
        CHECK(checks.missing_checks() == 0);
        // One more has its checksum again, which is compared.
        checks.stepped(*match, {});
        CHECK_FALSE(checks.heard(*match, std::array{fed(commands::Id::START_CHECKSUM, {OTHER})}));
    }

    SECTION("a start that is missing is counted once, and its late checksum settles it") {
        ReplayChecks checks(START);
        CHECK(checks.heard(*match, std::array{fed(commands::Id::FRAME_END, {})}));
        checks.stepped(*match, {});
        CHECK(checks.heard(*match, std::array{fed(commands::Id::FRAME_END, {}, true)}));
        CHECK(checks.missing_checks() == 1);
        CHECK(checks.heard(*match, std::array{fed(commands::Id::START_CHECKSUM, {START})}));
        CHECK(checks.late_checks() == 1);
        checks.stepped(*match, {});
        CHECK(checks.heard(*match, std::array{fed(commands::Id::FRAME_END, {}, true)}));
        CHECK(checks.missing_checks() == 1);
        CHECK_FALSE(checks.divergence());
    }

    SECTION("a start the match's machines disagreed on is not missing either") {
        ReplayChecks checks(START);
        CHECK(checks.heard(*match, std::array{fed(commands::Id::START_CHECKSUM, {OTHER}),
                                              fed(commands::Id::CHECKSUM_DISAGREED, {START})}));
        checks.stepped(*match, {});
        CHECK(checks.heard(*match, std::array{fed(commands::Id::FRAME_END, {}, true)}));
        CHECK(checks.start_disputed());
        CHECK(checks.missing_checks() == 0);
    }

    SECTION("an instant replay") {
        match->transient.sync.replaying = 1;
        ReplayChecks checks(START);
        CHECK(checks.heard(*match, std::array{fed(commands::Id::FRAME_END, {})}));
        CHECK(checks.missing_checks() == 0);
    }
}

TEST_CASE("with checked command sizes, a chat and a blob may come before the start only with their teams",
          "[replay-checks]") {
    const auto match = first_frame();
    match->setup.checks_command_sizes = 1;

    const auto skips = [&match](const FedCommand& first) {
        ReplayChecks checks(START);
        CHECK(checks.heard(*match, std::array{first, fed(commands::Id::START_CHECKSUM, {START})}));
        return checks.missing_checks() == 1;
    };

    CHECK(skips(fed(commands::Id::CHAT, {})));
    CHECK_FALSE(skips(blob(1)));
    CHECK(skips(blob(0)));
    CHECK(skips(fed(commands::Id::TEAM_CONTROL, {})));

    match->settings.participant_count = 1;
    CHECK_FALSE(skips(fed(commands::Id::CHAT, {})));
    CHECK(skips(blob(1)));
}

TEST_CASE("a command outside the checksum set before a sync point's command 8 skips its check", "[replay-checks]") {
    const auto match = synced_match();
    const std::uint32_t sync = wh::sim::match_checksum(*match);

    SECTION("not by a command of the set, which leaves it due") {
        for (const std::int32_t id : {6, 10, 12, 13, 15, 43, 96, 97, 99, 102, 103, 107, 109, 110, 111, 112, 116, 119}) {
            INFO(id);
            ReplayChecks checks(START);
            checks.stepped(*match, {});
            CHECK(checks.heard(*match, std::array{fed(static_cast<commands::Id>(id), {0, 0, 0})}));
            CHECK(checks.heard(*match, std::array{fed(commands::Id::SYNC_CHECKSUM, {7, sync})}));
            CHECK(checks.sync_checks() == 1);
            CHECK(checks.missing_checks() == 0);
        }
    }

    SECTION("said, with peers too while a team of theirs is in play") {
        match->settings.peers = true;
        match->transient.active_teams.with_player = 1;
        ReplayChecks checks(START);
        checks.stepped(*match, {});
        CHECK(checks.heard(*match, std::array{fed(commands::Id::FRAME_END, {})}));
        CHECK(checks.missing_checks() == 1);
    }

    SECTION("in frame 0, where the start isn't checked") {
        match->data.frame.frame = 0;
        match->transient.sync.snapshot_frame = 0;
        match->settings.container_format = 8U;
        ReplayChecks checks(START);
        checks.stepped(*match, {});
        CHECK(checks.heard(*match, std::array{fed(commands::Id::FRAME_END, {})}));
        CHECK(checks.missing_checks() == 0);
        // The check went: the sync point's command 8 after it is spurious.
        CHECK(checks.heard(*match, std::array{fed(commands::Id::SYNC_CHECKSUM, {0, sync})}));
        CHECK(checks.spurious_checks() == 1);
    }

    SECTION("said") {
        ReplayChecks checks(START);
        checks.stepped(*match, {});
        // A chat is in the set; the frame command isn't.
        CHECK(checks.heard(*match, std::array{fed(commands::Id::CHAT, {})}));
        CHECK(checks.missing_checks() == 0);
        CHECK(checks.heard(*match, std::array{fed(commands::Id::FRAME_END, {})}));
        CHECK(checks.missing_checks() == 1);
        CHECK_FALSE(checks.divergence());
    }

    SECTION("not said before the format that checks the start, nor with peers and no team of theirs in play") {
        for (const bool peers : {false, true}) {
            match->settings.peers = peers;
            match->settings.container_format = peers ? wh::protocol::wagame::NEWEST_FORMAT : 8U;
            ReplayChecks checks(START);
            checks.stepped(*match, {});
            CHECK(checks.heard(*match, std::array{fed(commands::Id::FRAME_END, {})}));
            CHECK(checks.missing_checks() == 0);
        }
    }
}

TEST_CASE("with peers, the surrender of the team in play leaves nothing to compare in the rest of the step",
          "[replay-checks]") {
    constexpr auto SURRENDER = static_cast<commands::Id>(43);
    constexpr auto WALK_RIGHT = static_cast<commands::Id>(31);
    // Team 1 is in play, team 2 is not, and frame 7 is a sync point.
    const auto match = synced_match();
    match->settings.peers = true;
    match->transient.active_teams.with_player = 1;
    match->data.teams.teams[0].active_worm = 1;
    ReplayChecks checks(START);
    const FedCommand wrong = fed(commands::Id::SYNC_CHECKSUM, {7, OTHER});
    const FedCommand frame_end = fed(commands::Id::FRAME_END, {});
    const auto kind = [&checks] {
        return checks.divergence().transform([](const Divergence& parted) { return parted.kind; });
    };

    SECTION("a checksum that differs") {
        checks.stepped(*match, {});

        SECTION("after its surrender") {
            CHECK(checks.heard(*match, std::array{fed(SURRENDER, {1}), wrong, frame_end}));
            CHECK_FALSE(checks.divergence());
            CHECK(checks.sync_checks() == 0);
            CHECK(checks.missing_checks() == 0);

            // The next step is looked at as the match stands then.
            take_sync_point(*match, checks, 8);
            CHECK_FALSE(checks.heard(*match, std::array{fed(commands::Id::SYNC_CHECKSUM, {8, OTHER})}));
        }

        SECTION("before it") {
            CHECK_FALSE(checks.heard(*match, std::array{wrong, fed(SURRENDER, {1}), frame_end}));
            CHECK(kind() == std::optional(Divergence::Kind::SYNC_CHECKSUM));
        }

        SECTION("after the surrender of a team not in play, or of none") {
            for (const std::uint32_t team : {2U, 0U, 7U}) {
                CAPTURE(team);
                ReplayChecks others(START);
                others.stepped(*match, {});
                CHECK_FALSE(others.heard(*match, std::array{fed(SURRENDER, {team}), wrong, frame_end}));
            }
        }

        SECTION("after the surrender of one of two teams in play") {
            match->transient.active_teams.with_player = 2;
            match->data.teams.teams[1].active_worm = 1;
            CHECK_FALSE(checks.heard(*match, std::array{fed(SURRENDER, {1}), wrong, frame_end}));
        }

        SECTION("after its surrender, in a recording made without peers") {
            match->settings.peers = false;
            CHECK_FALSE(checks.heard(*match, std::array{fed(SURRENDER, {1}), wrong, frame_end}));
            CHECK(kind() == std::optional(Divergence::Kind::SYNC_CHECKSUM));
        }
    }

    SECTION("a checksum with no sync point due") {
        CHECK(checks.heard(
            *match, std::array{fed(SURRENDER, {1}),
                               fed(commands::Id::SYNC_CHECKSUM, {7, wh::sim::match_checksum(*match)}), frame_end}));
        CHECK_FALSE(checks.divergence());

        ReplayChecks others(START);
        CHECK_FALSE(others.heard(*match, std::array{fed(SURRENDER, {2}), wrong, frame_end}));
    }

    SECTION("a command that skips the check due, then the checksum") {
        checks.stepped(*match, {});
        CHECK(checks.heard(*match, std::array{fed(SURRENDER, {1}), fed(WALK_RIGHT, {1}), wrong, frame_end}));
        CHECK_FALSE(checks.divergence());
        CHECK(checks.missing_checks() == 0);

        ReplayChecks others(START);
        others.stepped(*match, {});
        CHECK(others.heard(*match, std::array{fed(SURRENDER, {2}), fed(WALK_RIGHT, {1}), frame_end}));
        CHECK(others.missing_checks() == 1);
    }
}

TEST_CASE("a sync point's checksum missing when it is due is counted, and the recording plays on", "[replay-checks]") {
    // A host that left just as the sync point of frame 7 fell due: the frame's
    // step has its reports, its leaving, its team's surrender and the frame's
    // end, and no checksum.
    const auto match = synced_match();
    match->transient.active_teams.with_player = 1;
    const std::uint32_t sync = wh::sim::match_checksum(*match);
    ReplayChecks checks(START);
    checks.stepped(*match, {});
    CHECK(checks.heard(*match, std::array{fed(commands::Id::BLOB, {0, 0, 0}), fed(commands::Id::PLAYER_LEFT, {0, 0}),
                                          fed(commands::Id::PLAYER_LEFT, {0, 0}),
                                          fed(static_cast<commands::Id>(43), {1}), fed(commands::Id::FRAME_END, {})}));
    CHECK(checks.missing_checks() == 1);
    CHECK_FALSE(checks.divergence());
    take_plain_step(*match, checks, 8);

    SECTION("a late one that is equal, with no team of a player's left in play") {
        match->transient.active_teams.with_player = 0;
        CHECK(checks.heard(*match,
                           std::array{fed(commands::Id::SYNC_CHECKSUM, {7, sync}), fed(commands::Id::FRAME_END, {})}));
        CHECK(checks.late_checks() == 1);
        CHECK(checks.sync_checks() == 0);
        CHECK(checks.spurious_checks() == 0);
        CHECK_FALSE(checks.divergence());

        // Another for that point is one with none due.
        match->transient.active_teams.with_player = 1;
        CHECK(checks.heard(*match, std::array{fed(commands::Id::SYNC_CHECKSUM, {7, OTHER})}));
        CHECK(checks.spurious_checks() == 1);
    }

    SECTION("a late one that differs is the divergence") {
        CHECK_FALSE(checks.heard(*match, std::array{fed(commands::Id::SYNC_CHECKSUM, {7, sync + 1})}));
        CHECK(checks.divergence() == std::optional(Divergence{.kind = Divergence::Kind::SYNC_CHECKSUM,
                                                              .step = 2,
                                                              .recorded = sync + 1,
                                                              .ours = sync,
                                                              .command_offset = OFFSET}));
        CHECK(checks.late_checks() == 0);
    }

    SECTION("one that never comes: the later sync points are still checked") {
        take_sync_point(*match, checks, 20);
        const std::uint32_t next = wh::sim::match_checksum(*match);
        CHECK(checks.heard(*match, std::array{fed(commands::Id::SYNC_CHECKSUM, {20, next})}));
        CHECK(checks.sync_checks() == 1);
        CHECK(checks.missing_checks() == 1);
        CHECK(checks.late_checks() == 0);

        take_sync_point(*match, checks, 30);
        CHECK_FALSE(checks.heard(*match, std::array{fed(commands::Id::SYNC_CHECKSUM, {30, OTHER})}));
        CHECK(checks.divergence().transform([](const Divergence& parted) { return parted.kind; }) ==
              std::optional(Divergence::Kind::SYNC_CHECKSUM));
    }

    SECTION("a late one is compared with its own point's checksum, and leaves the later point's due") {
        take_sync_point(*match, checks, 20);
        const std::uint32_t next = wh::sim::match_checksum(*match);
        REQUIRE(next != sync);

        SECTION("its own") {
            CHECK(checks.heard(*match, std::array{fed(commands::Id::SYNC_CHECKSUM, {7, sync}),
                                                  fed(commands::Id::SYNC_CHECKSUM, {20, next})}));
            CHECK(checks.late_checks() == 1);
            CHECK(checks.sync_checks() == 1);
        }

        SECTION("the later point's") {
            CHECK_FALSE(checks.heard(*match, std::array{fed(commands::Id::SYNC_CHECKSUM, {7, next})}));
            CHECK(checks.divergence().transform([](const Divergence& parted) { return parted.ours; }) ==
                  std::optional(sync));
        }
    }

    SECTION("one for a frame that was no sync point is a divergence while the point's is missing") {
        match->transient.active_teams.with_player = 0;
        CHECK_FALSE(checks.heard(*match, std::array{fed(commands::Id::SYNC_CHECKSUM, {6, OTHER})}));
        CHECK(checks.divergence() == std::optional(Divergence{.kind = Divergence::Kind::NO_SYNC_POINT,
                                                              .step = 2,
                                                              .recorded = OTHER,
                                                              .ours = 0,
                                                              .command_offset = OFFSET}));
    }

    SECTION("one for a frame that was no sync point is only noted once the missing one came") {
        CHECK(checks.heard(*match, std::array{fed(commands::Id::SYNC_CHECKSUM, {7, sync}),
                                              fed(commands::Id::SYNC_CHECKSUM, {6, OTHER})}));
        CHECK(checks.late_checks() == 1);
        CHECK(checks.spurious_checks() == 1);
        CHECK_FALSE(checks.divergence());
    }

    SECTION("one for a frame that was no sync point is only noted once a later point's was equal") {
        take_sync_point(*match, checks, 20);
        const std::uint32_t next = wh::sim::match_checksum(*match);
        CHECK(checks.heard(*match, std::array{fed(commands::Id::SYNC_CHECKSUM, {20, next}),
                                              fed(commands::Id::SYNC_CHECKSUM, {6, OTHER})}));
        CHECK(checks.sync_checks() == 1);
        CHECK(checks.spurious_checks() == 1);
        CHECK_FALSE(checks.divergence());

        SECTION("until another point's is missing") {
            take_sync_point(*match, checks, 30);
            CHECK(checks.heard(*match, std::array{fed(commands::Id::FRAME_END, {})}));
            CHECK_FALSE(checks.heard(*match, std::array{fed(commands::Id::SYNC_CHECKSUM, {6, OTHER})}));
            CHECK(checks.divergence().transform([](const Divergence& parted) { return parted.kind; }) ==
                  std::optional(Divergence::Kind::NO_SYNC_POINT));
        }

        SECTION("and the missing one is still compared when it comes") {
            CHECK_FALSE(checks.heard(*match, std::array{fed(commands::Id::SYNC_CHECKSUM, {7, sync + 1})}));
            CHECK(checks.divergence().transform([](const Divergence& parted) { return parted.ours; }) ==
                  std::optional(sync));
        }
    }

    SECTION("of two missing, a late one that is equal vouches for the earlier point and not for the later") {
        take_sync_point(*match, checks, 20);
        const std::uint32_t next = wh::sim::match_checksum(*match);
        CHECK(checks.heard(*match, std::array{fed(commands::Id::FRAME_END, {})}));

        SECTION("the later's came") {
            CHECK(checks.heard(*match, std::array{fed(commands::Id::SYNC_CHECKSUM, {20, next}),
                                                  fed(commands::Id::SYNC_CHECKSUM, {6, OTHER})}));
            CHECK(checks.spurious_checks() == 1);
        }

        SECTION("the earlier's came") {
            CHECK_FALSE(checks.heard(*match, std::array{fed(commands::Id::SYNC_CHECKSUM, {7, sync}),
                                                        fed(commands::Id::SYNC_CHECKSUM, {6, OTHER})}));
            CHECK(checks.late_checks() == 1);
        }
    }

    SECTION("two missing in a row are each compared with their own") {
        take_sync_point(*match, checks, 20);
        const std::uint32_t next = wh::sim::match_checksum(*match);
        CHECK(checks.heard(*match, std::array{fed(commands::Id::FRAME_END, {})}));
        CHECK(checks.missing_checks() == 2);
        CHECK(checks.heard(*match, std::array{fed(commands::Id::SYNC_CHECKSUM, {20, next}),
                                              fed(commands::Id::SYNC_CHECKSUM, {7, sync})}));
        CHECK(checks.late_checks() == 2);
        CHECK_FALSE(checks.divergence());
    }
}

TEST_CASE("a second checksum for an older point already checked is only noted while a later one's is missing",
          "[replay-checks]") {
    const auto match = synced_match();
    ReplayChecks checks(START);
    for (const std::uint32_t frame : {7U, 20U}) {
        take_sync_point(*match, checks, frame);
        const std::uint32_t sync = wh::sim::match_checksum(*match);
        CHECK(checks.heard(*match, std::array{fed(commands::Id::SYNC_CHECKSUM, {frame, sync})}));
    }

    take_sync_point(*match, checks, 30);
    CHECK(checks.heard(*match, std::array{fed(commands::Id::FRAME_END, {})}));
    CHECK(checks.missing_checks() == 1);

    // Not the last point, nor the one that is missing.
    CHECK(checks.heard(*match, std::array{fed(commands::Id::SYNC_CHECKSUM, {7, OTHER})}));
    CHECK(checks.spurious_checks() == 1);
    CHECK_FALSE(checks.divergence());
    CHECK_FALSE(checks.heard(*match, std::array{fed(commands::Id::SYNC_CHECKSUM, {6, OTHER})}));
}

TEST_CASE("a step that ends with no frame takes no sync point again", "[replay-checks]") {
    const auto match = synced_match();
    const std::uint32_t sync = wh::sim::match_checksum(*match);
    ReplayChecks checks(START);
    checks.stepped(*match, {});

    SECTION("one that was missing is missing once, and its late checksum is still its own") {
        // A key, then a report that ends the step.
        CHECK(checks.heard(
            *match, std::array{fed(static_cast<commands::Id>(38), {0}), fed(commands::Id::TEAM_STATUS, {0, 1})}));
        ++match->data.random.match_random;
        REQUIRE(wh::sim::match_checksum(*match) != sync);
        checks.stepped(*match, {});
        CHECK(checks.heard(*match, std::array{fed(commands::Id::FRAME_END, {})}));
        CHECK(checks.missing_checks() == 1);

        take_plain_step(*match, checks, 8);
        CHECK(checks.heard(*match, std::array{fed(commands::Id::SYNC_CHECKSUM, {7, sync})}));
        CHECK(checks.late_checks() == 1);
        CHECK_FALSE(checks.divergence());
    }

    SECTION("one that was checked is not due again") {
        CHECK(checks.heard(
            *match, std::array{fed(commands::Id::SYNC_CHECKSUM, {7, sync}), fed(commands::Id::TEAM_STATUS, {0, 1})}));
        checks.stepped(*match, {});
        CHECK(checks.heard(*match, std::array{fed(commands::Id::FRAME_END, {})}));
        CHECK(checks.sync_checks() == 1);
        CHECK(checks.missing_checks() == 0);
    }
}

TEST_CASE("a command 8 for this frame before any sync point is a divergence", "[replay-checks]") {
    const auto match = first_frame();
    ReplayChecks checks(START);
    CHECK(checks.heard(*match, std::array{fed(commands::Id::START_CHECKSUM, {START})}));
    // A step that took no sync point leaves none.
    match->data.frame.frame = 1;
    checks.stepped(*match, {});
    CHECK_FALSE(checks.heard(*match, std::array{fed(commands::Id::SYNC_CHECKSUM, {1, OTHER})}));
    CHECK(checks.divergence() == std::optional(Divergence{.kind = Divergence::Kind::NO_SYNC_POINT,
                                                          .step = 1,
                                                          .recorded = OTHER,
                                                          .ours = 0,
                                                          .command_offset = OFFSET}));
}

TEST_CASE("a step that took only a part of its commands leaves no sync point", "[replay-checks]") {
    const auto match = synced_match();
    ReplayChecks checks(START);
    const std::vector<wh::sim::Command> handed(2);
    TakenStep step{};
    step.commands = handed;
    step.taken = 1;
    checks.stepped(*match, step);
    CHECK_FALSE(checks.heard(*match, std::array{fed(commands::Id::SYNC_CHECKSUM, {7, OTHER})}));
    CHECK(checks.divergence().transform([](const Divergence& parted) { return parted.kind; }) ==
          std::optional(Divergence::Kind::NO_SYNC_POINT));
}

TEST_CASE("a command a step was handed before is not checked again", "[replay-checks]") {
    const auto match = played();
    ReplayChecks checks(START);
    CHECK(checks.heard(*match, std::array{fed(commands::Id::START_CHECKSUM, {OTHER}, true)}));
    CHECK_FALSE(checks.divergence());
    CHECK_FALSE(checks.start_checked());
}

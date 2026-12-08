// SPDX-License-Identifier: GPL-3.0-or-later
// The rules a match takes from the oldest participant
// (the participants' traits, setup/participant_rules.hh): each rule is fixed
// from some logic version, follows the first participant (or the majority)
// below it, and a played recording follows its local participant. Every rule
// was checked against WA.exe's on swept blocks; these tests pin each path.
#include <wh/sim/setup/participant_rules.hh>

#include <catch2/catch_test_macros.hpp>

#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <memory>
#include <utility>

using namespace wh::sim;
using namespace wh::sim::setup;

namespace {

struct Peer {
    std::int32_t build = 0;
    std::int32_t engine_version = 0;
    std::int32_t message_set = 0;
};

std::unique_ptr<SettingsBlock> block_of(std::int32_t logic_version, std::initializer_list<Peer> peers = {}) {
    auto block = std::make_unique<SettingsBlock>();
    block->logic_version = logic_version;
    std::size_t index = 0;

    for (const Peer& peer : peers) {
        block->participants[index].build = peer.build;
        block->participants[index].engine_version = peer.engine_version;
        block->participants[index].message_set = peer.message_set;
        ++index;
    }

    block->participant_count = static_cast<std::uint8_t>(index);
    return block;
}

// A played recording, with its local participant and its own build.
std::unique_ptr<SettingsBlock> played(std::unique_ptr<SettingsBlock> block, std::int8_t local,
                                      std::int32_t recording_build = 0) {
    block->plays_recording = 1;
    block->local_participant = local;
    block->build = recording_build;
    return block;
}

MatchSetup rules_of(const SettingsBlock& block) {
    MatchSetup setup;
    classify_participants(block, setup);
    return setup;
}

}  // namespace

TEST_CASE("each participant is marked when its build is 57 to 72", "[setup][participants]") {
    const MatchSetup rules = rules_of(*block_of(500, {{.build = 56}, {.build = 57}, {.build = 72}, {.build = 73}}));
    CHECK(rules.participant_builds_57_to_72[0] == 0);
    CHECK(rules.participant_builds_57_to_72[1] == 1);
    CHECK(rules.participant_builds_57_to_72[2] == 1);
    CHECK(rules.participant_builds_57_to_72[3] == 0);
    CHECK(rules.participant_builds_57_to_72[4] == 0);
}

TEST_CASE("a peer-flagged block from logic 72 skips the resync when player 0 has no team", "[setup][participants]") {
    const auto block = block_of(72);
    CHECK(rules_of(*block).no_checksum_resync == 0);
    block->standard_participants = 1;
    CHECK(rules_of(*block).no_checksum_resync == 1);
    block->team_count = 2;
    block->roster[0].player = 1;
    block->roster[1].player = 0;
    CHECK(rules_of(*block).no_checksum_resync == 0);
    block->roster[1].player = 2;
    CHECK(rules_of(*block).no_checksum_resync == 1);
    block->logic_version = 71;
    CHECK(rules_of(*block).no_checksum_resync == 0);
}

TEST_CASE("the checksum's glyph numbers follow the logic version and old recordings", "[setup][participants]") {
    CHECK(rules_of(*block_of(33)).checksum_glyph_mode == ChecksumGlyphs::WA_3_6_22);
    CHECK(rules_of(*block_of(42)).checksum_glyph_mode == ChecksumGlyphs::WA_3_6_22);
    CHECK(rules_of(*block_of(43)).checksum_glyph_mode == ChecksumGlyphs::CURRENT);
    CHECK(rules_of(*block_of(32, {{.build = -1}})).checksum_glyph_mode == ChecksumGlyphs::CURRENT);
    CHECK(rules_of(*played(block_of(32), 0)).checksum_glyph_mode == ChecksumGlyphs::CURRENT);
    const MatchSetup without_local = rules_of(*played(block_of(32, {{.build = 5}}), -1));
    CHECK(without_local.checksum_glyph_mode == ChecksumGlyphs::LOGGED);
    CHECK(without_local.checksum_log_count == -1);
    CHECK(rules_of(*played(block_of(32, {{.build = -1}}), 0)).checksum_glyph_mode == ChecksumGlyphs::LOGGED);
    const MatchSetup built = rules_of(*played(block_of(32, {{.build = 5}}), 0));
    CHECK(built.checksum_glyph_mode == ChecksumGlyphs::CURRENT);
    CHECK(built.checksum_log_count == 0);
}

TEST_CASE("the worm order loosens from build 68, a recording's local peer deciding below 144",
          "[setup][participants]") {
    CHECK(rules_of(*block_of(90)).loose_worm_order == 1);
    CHECK(rules_of(*block_of(89)).loose_worm_order == 0);
    CHECK(rules_of(*block_of(89, {{.build = 68}})).loose_worm_order == 1);
    CHECK(rules_of(*block_of(89, {{.build = 67}})).loose_worm_order == 0);
    // The local participant's build: below 68 no, from 68 to 143 yes, from 144
    // the first participant's answer.
    CHECK(rules_of(*played(block_of(89, {{.build = 100}, {.build = 67}}), 1)).loose_worm_order == 0);
    CHECK(rules_of(*played(block_of(89, {{.build = 0}, {.build = 143}}), 1)).loose_worm_order == 1);
    CHECK(rules_of(*played(block_of(89, {{.build = 0}, {.build = 144}}), 1)).loose_worm_order == 0);
    CHECK(rules_of(*played(block_of(89, {{.build = 70}, {.build = 144}}), 1)).loose_worm_order == 1);
    // Without a local participant, the recording's build.
    CHECK(rules_of(*played(block_of(89, {{.build = 0}}), -1, 100)).loose_worm_order == 1);
}

TEST_CASE("the panel weighs health from build 121, or from logic 129 without peers", "[setup][participants]") {
    CHECK(rules_of(*block_of(130)).standings_weigh_health == 1);
    CHECK(rules_of(*block_of(129)).standings_weigh_health == 1);
    CHECK(rules_of(*block_of(128)).standings_weigh_health == 0);
    CHECK(rules_of(*played(block_of(129), 0, 120)).standings_weigh_health == 0);
    CHECK(rules_of(*played(block_of(129), 0, 121)).standings_weigh_health == 1);
    CHECK(rules_of(*block_of(129, {{.build = 121}})).standings_weigh_health == 1);
    CHECK(rules_of(*block_of(129, {{.build = 120}})).standings_weigh_health == 0);
    CHECK(rules_of(*played(block_of(129, {{.build = 0}}), 0)).standings_weigh_health == 0);
}

TEST_CASE("the turn control is notified for builds 109 to 137, command sizes checked from 104",
          "[setup][participants]") {
    MatchSetup rules = rules_of(*block_of(135, {{.build = 109}}));
    CHECK(rules.step_notifies_turn == 1);
    CHECK(rules.checks_command_sizes == 1);
    CHECK(rules_of(*block_of(135, {{.build = 138}})).step_notifies_turn == 0);
    CHECK(rules_of(*block_of(136, {{.build = 109}})).step_notifies_turn == 0);
    CHECK(rules_of(*block_of(135)).step_notifies_turn == 0);
    rules = rules_of(*played(block_of(135, {{.build = 0}, {.build = 103}}), 1));
    CHECK(rules.step_notifies_turn == 0);
    CHECK(rules.checks_command_sizes == 0);
    rules = rules_of(*played(block_of(135, {{.build = 0}, {.build = 137}}), 1));
    CHECK(rules.step_notifies_turn == 1);
    CHECK(rules.checks_command_sizes == 1);
    CHECK(rules_of(*played(block_of(135), 0, 0)).checks_command_sizes == 1);
}

TEST_CASE("a sheep is withheld from logic 182, and from build 180 between logic 175 and 181", "[setup][participants]") {
    CHECK(rules_of(*block_of(182)).withholds_a_sheep == 1);
    CHECK(rules_of(*block_of(174, {{.build = 500}})).withholds_a_sheep == 0);
    CHECK(rules_of(*block_of(175)).withholds_a_sheep == 1);
    CHECK(rules_of(*played(block_of(175), 0, 179)).withholds_a_sheep == 0);
    CHECK(rules_of(*played(block_of(175), 0, 180)).withholds_a_sheep == 1);
    CHECK(rules_of(*block_of(181, {{.build = 180}})).withholds_a_sheep == 1);
    CHECK(rules_of(*block_of(181, {{.build = 179}})).withholds_a_sheep == 0);
}

TEST_CASE("events are announced for builds 217 to 221", "[setup][participants]") {
    CHECK(rules_of(*block_of(500)).announce_events == 0);
    CHECK(rules_of(*played(block_of(500), 0, 217)).announce_events == 1);
    // Older and newer peers together: the first decides.
    CHECK(rules_of(*block_of(500, {{.build = 100}, {.build = 218}})).announce_events == 0);
    CHECK(rules_of(*block_of(500, {{.build = 218}, {.build = 100}})).announce_events == 1);
    // Otherwise any peer from 217 to 221.
    CHECK(rules_of(*block_of(500, {{.build = 300}, {.build = 221}})).announce_events == 1);
    CHECK(rules_of(*block_of(500, {{.build = 300}, {.build = 222}})).announce_events == 0);
    CHECK(rules_of(*played(block_of(500, {{.build = 218}, {.build = 300}}), 1)).announce_events == 1);
}

TEST_CASE("plural speech follows the old peers' message sets", "[setup][participants]") {
    CHECK(rules_of(*block_of(500)).plural_speech == 0);
    CHECK(rules_of(*block_of(500, {{.build = 100, .message_set = 3}})).plural_speech == 1);
    CHECK(rules_of(*block_of(500, {{.build = 100, .message_set = 2}})).plural_speech == 0);
    CHECK(rules_of(*block_of(500, {{.build = 230, .message_set = 3}})).plural_speech == 0);
    // A first peer without a set, or from build 255, goes with the majority:
    // set 3 for, other sets and builds 222 to 254 against, set -1 and builds
    // from 255 abstaining.
    CHECK(
        rules_of(*block_of(500, {{.build = 100, .message_set = -1}, {.build = 100, .message_set = 3}})).plural_speech ==
        1);
    CHECK(
        rules_of(*block_of(500, {{.build = 100, .message_set = -1}, {.build = 100, .message_set = 2}})).plural_speech ==
        0);
    CHECK(rules_of(*block_of(500, {{.build = 300},
                                   {.build = 100, .message_set = 3},
                                   {.build = 230, .message_set = 3},
                                   {.build = 100, .message_set = -1}}))
              .plural_speech == 0);
    CHECK(rules_of(*block_of(500, {{.build = 300}, {.build = 100, .message_set = 3}, {.build = 400}})).plural_speech ==
          1);
    // A recording's local peer below 222 with a set decides.
    CHECK(rules_of(*played(block_of(500, {{.build = 100, .message_set = 3}, {.build = 100, .message_set = 2}}), 1))
              .plural_speech == 0);
    CHECK(rules_of(*played(block_of(500, {{.build = 100, .message_set = 3}, {.build = 100, .message_set = -1}}), 1))
              .plural_speech == 1);
    CHECK(rules_of(*played(block_of(500, {{.build = 100, .message_set = 3}, {.build = 222, .message_set = 2}}), 1))
              .plural_speech == 1);
    CHECK(rules_of(*played(block_of(500, {{.build = 100, .message_set = 3}}), -1)).plural_speech == 1);
}

TEST_CASE("the scatter is mirrored for build 58 below logic 84", "[setup][participants]") {
    CHECK(rules_of(*block_of(84, {{.build = 58}})).mirrored_scatter == 0);
    CHECK(rules_of(*block_of(83)).mirrored_scatter == 1);
    CHECK(rules_of(*block_of(82)).mirrored_scatter == 0);
    CHECK(rules_of(*block_of(82, {{.build = 58}})).mirrored_scatter == 1);
    // From build 304 the peers below it vote.
    CHECK(rules_of(*block_of(82, {{.build = 304}, {.build = 58}, {.build = 58}, {.build = 1}})).mirrored_scatter == 1);
    CHECK(rules_of(*block_of(82, {{.build = 304}, {.build = 58}, {.build = 1}})).mirrored_scatter == 0);
    CHECK(rules_of(*played(block_of(82, {{.build = 58}}), -1)).mirrored_scatter == 0);
    CHECK(rules_of(*played(block_of(82, {{.build = 58}, {.build = 1}}), 1)).mirrored_scatter == 0);
    CHECK(rules_of(*played(block_of(82, {{.build = 58}, {.build = 400}}), 1)).mirrored_scatter == 1);
}

TEST_CASE("the team state rule holds from logic -1 to 258 and asks old peers below it", "[setup][participants]") {
    CHECK(rules_of(*block_of(259)).team_state_rule == 0);
    CHECK(rules_of(*block_of(-1)).team_state_rule == 1);
    CHECK(rules_of(*block_of(-2)).team_state_rule == 0);
    CHECK(rules_of(*played(block_of(-2), 0, 367)).team_state_rule == 1);
    // `build ^ 1 < 369`: 368 becomes 369.
    CHECK(rules_of(*played(block_of(-2), 0, 368)).team_state_rule == 0);
    CHECK(rules_of(*block_of(-2, {{.build = 0}})).team_state_rule == 1);
    CHECK(rules_of(*block_of(-2, {{.build = -1, .engine_version = -1}})).team_state_rule == 1);
    CHECK(rules_of(*block_of(-2, {{.build = -1, .engine_version = -2}})).team_state_rule == 0);
    CHECK(rules_of(*block_of(-2, {{.build = 400}, {.build = -1, .engine_version = -2}})).team_state_rule == 0);
    CHECK(rules_of(*played(block_of(-2, {{.build = -1, .engine_version = -2}}), -1)).team_state_rule == 1);
}

TEST_CASE("cluster drops keep the countdown from logic 52 to 265 and for build 6 on below", "[setup][participants]") {
    CHECK(rules_of(*block_of(266)).cluster_drop_keeps_countdown == 0);
    CHECK(rules_of(*block_of(52)).cluster_drop_keeps_countdown == 1);
    const auto block = block_of(51);
    CHECK(rules_of(*block).cluster_drop_keeps_countdown == 0);
    block->header_format = 15;
    CHECK(rules_of(*block).cluster_drop_keeps_countdown == 1);
    block->header_format = 16;
    block->build = 6;
    CHECK(rules_of(*block).cluster_drop_keeps_countdown == 1);
    CHECK(rules_of(*block_of(51, {{.build = 5, .engine_version = 52}})).cluster_drop_keeps_countdown == 1);
    CHECK(rules_of(*block_of(51, {{.build = 5, .engine_version = 51}})).cluster_drop_keeps_countdown == 0);
    CHECK(rules_of(*played(block_of(51, {{.build = 6}}), -1)).cluster_drop_keeps_countdown == 0);
}

TEST_CASE("team names are plain from build 222, and the old peers pick the reaction texts", "[setup][participants]") {
    MatchSetup rules = rules_of(*block_of(217, {{.build = 1, .message_set = 2}}));
    CHECK(rules.plain_team_names == 1);
    CHECK(rules.message_set == 7);
    CHECK(rules_of(*block_of(210)).plain_team_names == 1);
    CHECK(rules_of(*block_of(209)).plain_team_names == 0);
    CHECK(rules_of(*played(block_of(210), 0, 221)).plain_team_names == 0);
    CHECK(rules_of(*played(block_of(210), 0, 222)).plain_team_names == 1);
    rules = rules_of(*block_of(216, {{.build = 100, .message_set = 2}}));
    CHECK(rules.plain_team_names == 0);
    CHECK(rules.message_set == 2);
    rules = rules_of(*block_of(216, {{.build = 300, .message_set = 9}}));
    CHECK(rules.plain_team_names == 1);
    CHECK(rules.message_set == 7);
    // From build 533 the old peers vote for a set, the first to lead keeping
    // it on a tie; newer peers are plain when they are at least as many.
    rules = rules_of(*block_of(216, {{.build = 600, .message_set = 1},
                                     {.build = 100, .message_set = 4},
                                     {.build = 100, .message_set = 5},
                                     {.build = 100, .message_set = 5},
                                     {.build = 100, .message_set = 9},
                                     {.build = 300, .message_set = 4}}));
    CHECK(rules.message_set == 5);
    CHECK(rules.plain_team_names == 0);
    rules = rules_of(*block_of(216, {{.build = 600}, {.build = 300}}));
    CHECK(rules.plain_team_names == 1);
    CHECK(rules.message_set == 7);
    // A recording's local peer.
    CHECK(rules_of(*played(block_of(216, {{.build = 300}}), -1)).plain_team_names == 0);
    rules = rules_of(*played(block_of(216, {{.build = 300}, {.build = 100, .message_set = 6}}), 1));
    CHECK(rules.plain_team_names == 0);
    CHECK(rules.message_set == 6);
    rules = rules_of(*played(block_of(216, {{.build = 300, .message_set = 9}, {.build = 100, .message_set = 10}}), 1));
    CHECK(rules.message_set == 7);
    CHECK(rules_of(*played(block_of(216, {{.build = 300}, {.build = 600}}), 1)).plain_team_names == 1);
}

TEST_CASE("pickups after damage for builds 507 to 546 below logic 329", "[setup][participants]") {
    CHECK(rules_of(*block_of(329, {{.build = 507}})).pickups_after_damage == 0);
    CHECK(rules_of(*block_of(328)).pickups_after_damage == 0);
    CHECK(rules_of(*played(block_of(328), 0, 507)).pickups_after_damage == 1);
    CHECK(rules_of(*played(block_of(328), 0, 547)).pickups_after_damage == 0);
    CHECK(rules_of(*block_of(328, {{.build = 507}})).pickups_after_damage == 1);
    CHECK(rules_of(*block_of(328, {{.build = 506}})).pickups_after_damage == 0);
}

TEST_CASE("the control rules drop by one for old peers on the marked logic versions", "[setup][participants]") {
    auto block = block_of(36, {{.build = 314}});
    block->control_rules = 9;
    CHECK(rules_of(*block).control_rules == 8);
    block->logic_version = 37;
    CHECK(rules_of(*block).control_rules == 9);
    block = block_of(36, {{.build = 313}});
    block->control_rules = 9;
    CHECK(rules_of(*block).control_rules == 9);
    block = block_of(36);
    block->control_rules = 9;
    CHECK(rules_of(*block).control_rules == 9);
    block = played(block_of(36), 0, 314);
    block->control_rules = 9;
    CHECK(rules_of(*block).control_rules == 8);
    block->build = 560;
    CHECK(rules_of(*block).control_rules == 9);
}

TEST_CASE("the one old peer below build 583 is marked below logic 364", "[setup][participants]") {
    CHECK(rules_of(*block_of(364, {{.build = 1}})).participant_below_build_583[0] == 0);
    CHECK(rules_of(*block_of(363)).participant_below_build_583[0] == 0);
    CHECK(rules_of(*played(block_of(363), 0, 582)).participant_below_build_583[0] == 1);
    CHECK(rules_of(*block_of(363, {{.build = 582}, {.build = 1}})).participant_below_build_583[0] == 1);
    MatchSetup rules = rules_of(*block_of(363, {{.build = 600}, {.build = 700}, {.build = 1}}));
    CHECK(rules.participant_below_build_583[1] == 0);
    CHECK(rules.participant_below_build_583[2] == 1);
    rules = rules_of(*block_of(363, {{.build = 600}, {.build = 1}, {.build = 1}}));
    CHECK(rules.participant_below_build_583[1] == 0);
    CHECK(rules.participant_below_build_583[2] == 0);
    rules = rules_of(*played(block_of(363, {{.build = 1}, {.build = 1}}), 1));
    CHECK(rules.participant_below_build_583[0] == 0);
    CHECK(rules.participant_below_build_583[1] == 1);
    rules = rules_of(*played(block_of(363, {{.build = 1}, {.build = 583}}), 1));
    CHECK(rules.participant_below_build_583[0] == 1);
    CHECK(rules_of(*played(block_of(363, {{.build = 1}}), -1)).participant_below_build_583[0] == 1);
}

TEST_CASE("the snapshot rule holds from logic -2 to 131 and asks peers below it", "[setup][participants]") {
    CHECK(rules_of(*block_of(132)).snapshot_rule == 0);
    CHECK(rules_of(*block_of(-2)).snapshot_rule == 1);
    CHECK(rules_of(*block_of(-3)).snapshot_rule == 0);
    CHECK(rules_of(*played(block_of(-3), 0, 1002)).snapshot_rule == 1);
    CHECK(rules_of(*played(block_of(-3), 0, 1003)).snapshot_rule == 0);
    CHECK(rules_of(*block_of(-3, {{.build = -1, .engine_version = -2}})).snapshot_rule == 1);
    CHECK(rules_of(*block_of(-3, {{.build = -1, .engine_version = -3}})).snapshot_rule == 0);
    CHECK(rules_of(*played(block_of(-3, {{.build = 0}}), -1)).snapshot_rule == 1);
    CHECK(rules_of(*played(block_of(-3, {{.build = 0}, {.build = -1, .engine_version = -3}}), 1)).snapshot_rule == 0);
}

TEST_CASE("the snapshot layout is the oldest peers' build family below logic 132", "[setup][participants]") {
    CHECK(rules_of(*block_of(132, {{.build = 30}})).snapshot_layout == 0);

    // Without peers, the recording's build.
    struct Family {
        std::int32_t build;
        std::uint8_t family;
    };

    for (const Family expected : {Family{902, 0}, Family{255, 8}, Family{104, 7}, Family{98, 6}, Family{95, 5},
                                  Family{28, 4}, Family{26, 3}, Family{0, 2}, Family{-1, 1}}) {
        INFO(expected.build);
        const auto block = block_of(131);
        block->build = expected.build;
        CHECK(rules_of(*block).snapshot_layout == expected.family);
    }

    CHECK(rules_of(*block_of(131, {{.build = 100}})).snapshot_layout == 6);
    // From build 902 the largest family wins, the higher one on a tie.
    CHECK(rules_of(*block_of(131, {{.build = 902}, {.build = 30}, {.build = 100}, {.build = 100}})).snapshot_layout ==
          6);
    CHECK(rules_of(*block_of(131, {{.build = 902}, {.build = 30}, {.build = 100}})).snapshot_layout == 6);
    CHECK(rules_of(*block_of(131, {{.build = 902}, {.build = 100}, {.build = 30}})).snapshot_layout == 6);
    CHECK(rules_of(*block_of(131, {{.build = 902}, {.build = 30}, {.build = 30}, {.build = 100}})).snapshot_layout ==
          4);
    // ...unless the builds from 902 outnumber it and 902..961 alone match it.
    CHECK(rules_of(*block_of(131, {{.build = 902}, {.build = 30}})).snapshot_layout == 4);
    CHECK(rules_of(*block_of(131, {{.build = 902}, {.build = 950}, {.build = 30}})).snapshot_layout == 0);
    CHECK(rules_of(*block_of(131, {{.build = 962}, {.build = 962}, {.build = 30}})).snapshot_layout == 4);
    CHECK(rules_of(*block_of(131, {{.build = 902}, {.build = 962}, {.build = 30}, {.build = 30}})).snapshot_layout ==
          4);
    // A recording's local peer.
    CHECK(rules_of(*played(block_of(131, {{.build = 30}}), -1)).snapshot_layout == 1);
    CHECK(rules_of(*played(block_of(131, {{.build = 30}, {.build = 100}}), 1)).snapshot_layout == 6);
    CHECK(rules_of(
              *played(block_of(131, {{.build = 962}, {.build = 962}, {.build = 950}, {.build = 30}, {.build = 30}}), 2))
              .snapshot_layout == 0);
    CHECK(rules_of(*played(block_of(131, {{.build = 902}, {.build = 30}, {.build = 30}}), 0)).snapshot_layout == 4);
    CHECK(rules_of(*played(block_of(131, {{.build = 30}, {.build = 950}}), 1)).snapshot_layout == 4);
    CHECK(rules_of(*played(block_of(131, {{.build = 902}, {.build = 30}}), 1)).snapshot_layout == 4);
    CHECK(rules_of(*played(block_of(131, {{.build = 962}, {.build = 962}, {.build = 30}}), 0)).snapshot_layout == 4);
}

TEST_CASE("a '!' team's reaction marks are short for builds 51 to 152 and from 375, below logic 168",
          "[setup][participants]") {
    // Fixed from logic 168.
    CHECK(rules_of(*block_of(168, {{.build = 100}})).short_reaction_marks == 0);

    // The first participant below 533 decides.
    for (const auto& [build, short_marks] : {std::pair{50, 0}, std::pair{51, 1}, std::pair{152, 1}, std::pair{153, 0},
                                             std::pair{374, 0}, std::pair{375, 1}, std::pair{532, 1}}) {
        CAPTURE(build);
        CHECK(rules_of(*block_of(167, {{.build = build}})).short_reaction_marks == short_marks);
    }

    // Past it, the majority of the participants of message set 8 below 533.
    CHECK(rules_of(*block_of(167, {{.build = 533},
                                   {.build = 100, .message_set = 8},
                                   {.build = 200, .message_set = 8},
                                   {.build = 400, .message_set = 8}}))
              .short_reaction_marks == 1);
    CHECK(rules_of(*block_of(167, {{.build = 533},
                                   {.build = 100, .message_set = 7},
                                   {.build = 200, .message_set = 8},
                                   {.build = 600, .message_set = 8}}))
              .short_reaction_marks == 0);
    // Without participants a played recording below build 153 holds it.
    CHECK(rules_of(*played(block_of(100), -1, 152)).short_reaction_marks == 1);
    CHECK(rules_of(*played(block_of(100), -1, 153)).short_reaction_marks == 0);
    CHECK(rules_of(*block_of(100)).short_reaction_marks == 0);
    // A played recording follows its local participant below 533, and has
    // none without one.
    CHECK(rules_of(*played(block_of(100, {{.build = 200}, {.build = 100}}), 1)).short_reaction_marks == 1);
    CHECK(rules_of(*played(block_of(100, {{.build = 100}, {.build = 600}}), 1)).short_reaction_marks == 1);
    CHECK(rules_of(*played(block_of(100, {{.build = 100}}), -1)).short_reaction_marks == 0);
}
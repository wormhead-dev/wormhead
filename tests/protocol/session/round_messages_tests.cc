// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/protocol/session/round_messages.hh>

#include <catch2/catch_test_macros.hpp>

#include <cstddef>
#include <cstdint>
#include <limits>
#include <utility>
#include <variant>
#include <vector>

namespace session = wh::protocol::session;
namespace sha256 = wh::protocol::sha256;

namespace {

session::RoundNonce make_nonce(std::uint8_t seed) {
    session::RoundNonce nonce{};
    for (std::size_t index = 0; index < nonce.size(); ++index) {
        nonce.at(index) = static_cast<std::uint8_t>(seed + index);
    }

    return nonce;
}

session::RoundActionFrame rich_frame(std::uint16_t index) {
    session::RoundActionFrame frame;
    frame.frame_index = index;
    frame.elapsed = 0;
    frame.step_state = 2;
    frame.plays_back = true;
    frame.records = true;
    frame.online = true;
    frame.replay_again = true;
    frame.pan_threshold = 256;
    frame.camera_rest = -5;
    frame.phase = 1;
    frame.motion_dx = 12;
    frame.motion_dy = -7;
    frame.held = {0x0000000000000015ULL, 0x0000000000000003ULL};
    frame.repeated = {0x0000000000000004ULL, 0x0000000000000001ULL};
    return frame;
}

session::RoundActionFrame held_frame(std::uint16_t index, std::uint64_t low, std::uint64_t high = 0) {
    session::RoundActionFrame frame;
    frame.frame_index = index;
    frame.held = {low, high};
    return frame;
}

session::RoundActionFrame elapsed_frame(std::uint16_t index, std::int32_t elapsed) {
    session::RoundActionFrame frame;
    frame.frame_index = index;
    frame.elapsed = elapsed;
    return frame;
}

session::RoundActionFrame motion_frame(std::uint16_t index, std::int32_t dx, std::int32_t dy) {
    session::RoundActionFrame frame;
    frame.frame_index = index;
    frame.motion_dx = dx;
    frame.motion_dy = dy;
    return frame;
}

session::RoundTeamInput make_team(std::uint8_t team, std::uint16_t frame_count,
                                  std::vector<session::RoundActionFrame> frames = {}) {
    return {.team = team, .frame_count = frame_count, .frames = std::move(frames)};
}

session::RoundPayload make_payload(std::uint32_t round, std::vector<session::RoundTeamInput> teams = {}) {
    return {.round = round, .teams = std::move(teams)};
}

session::RoundValidation owner_rules(std::uint32_t round, std::uint8_t sender,
                                     std::size_t action_count = session::ROUND_MAX_ACTION_BITS) {
    session::RoundValidation rules;
    rules.expected_round = round;
    rules.sender_slot = sender;
    rules.action_count = action_count;
    rules.team_owners = {0, 1, 1, 2, -1, -1};
    rules.require_known_team_owner = true;
    return rules;
}

}  // namespace

TEST_CASE("round commit hashes bind round, sender, nonce and payload length", "[round][messages]") {
    const session::RoundNonce first = make_nonce(1);
    const session::RoundNonce second = make_nonce(2);
    const std::vector<std::uint8_t> payload{1, 2, 3, 4};

    const sha256::Digest base = session::round_commit_hash(7, 1, first, payload);
    CHECK(base == session::round_commit_hash(7, 1, first, payload));
    CHECK(base != session::round_commit_hash(8, 1, first, payload));
    CHECK(base != session::round_commit_hash(7, 2, first, payload));
    CHECK(base != session::round_commit_hash(7, 1, second, payload));
    CHECK(base != session::round_commit_hash(7, 1, first, std::vector<std::uint8_t>{1, 2, 3}));
    CHECK(session::round_commit_hash(0, 0, first, {}) != session::round_commit_hash(0, 0, second, {}));
}

TEST_CASE("round payload round-trips sparse and rich action frames canonically", "[round][messages]") {
    const session::RoundValidation rules = owner_rules(3, 1, 117);
    const session::RoundPayload payload =
        make_payload(3, {make_team(2, 250, {rich_frame(0), rich_frame(249)}),
                         make_team(3, 12, {elapsed_frame(4, 0), motion_frame(10, -3, 9)})});

    const auto encoded = session::encode_round_payload(payload, rules);
    REQUIRE(encoded.has_value());
    const auto decoded = session::decode_round_payload(*encoded, rules);
    REQUIRE(decoded.has_value());
    CHECK(*decoded == payload);

    const auto reencoded = session::encode_round_payload(*decoded, rules);
    REQUIRE(reencoded.has_value());
    CHECK(*reencoded == *encoded);

    session::RoundActionFrame only_dy = motion_frame(1, 0, 5);
    session::RoundActionFrame only_flag;
    only_flag.frame_index = 2;
    only_flag.online = true;
    session::RoundActionFrame only_rest;
    only_rest.frame_index = 3;
    only_rest.camera_rest = 7;
    session::RoundActionFrame only_phase;
    only_phase.frame_index = 4;
    only_phase.phase = 2;
    const session::RoundPayload sparse_fields =
        make_payload(3, {make_team(2, 6, {only_dy, only_flag, only_rest, only_phase})});
    const auto sparse_bytes = session::encode_round_payload(sparse_fields, rules);
    REQUIRE(sparse_bytes.has_value());
    CHECK(session::decode_round_payload(*sparse_bytes, rules).value() == sparse_fields);

    const session::RoundPayload empty = make_payload(3);
    const auto empty_bytes = session::encode_round_payload(empty, rules);
    REQUIRE(empty_bytes.has_value());
    CHECK(session::decode_round_payload(*empty_bytes, rules).value() == empty);

    const session::RoundPayload idle_team = make_payload(3, {make_team(2, 250)});
    const auto idle_bytes = session::encode_round_payload(idle_team, rules);
    REQUIRE(idle_bytes.has_value());
    CHECK(idle_bytes->size() == 11);
    CHECK(session::decode_round_payload(*idle_bytes, rules).value() == idle_team);
}

TEST_CASE("round payload rejects unauthorized teams, unsorted entries, bad bits and truncation", "[round][messages]") {
    const session::RoundValidation rules = owner_rules(5, 1, 60);

    CHECK(session::encode_round_payload(make_payload(4), rules).error() == session::RoundError::WRONG_ROUND);

    session::RoundPayload too_many = make_payload(5);
    for (std::uint8_t team = 1; team <= 7; ++team) {
        too_many.teams.push_back(make_team(team, 0));
    }
    CHECK(session::encode_round_payload(too_many, rules).error() == session::RoundError::OUT_OF_RANGE);

    CHECK(session::encode_round_payload(make_payload(5, {make_team(1, 1)}), rules).error() ==
          session::RoundError::UNAUTHORIZED_TEAM);

    CHECK(session::encode_round_payload(make_payload(5, {make_team(0, 1)}), rules).error() ==
          session::RoundError::OUT_OF_RANGE);
    CHECK(session::encode_round_payload(make_payload(5, {make_team(7, 1)}), rules).error() ==
          session::RoundError::OUT_OF_RANGE);
    CHECK(session::encode_round_payload(make_payload(5, {make_team(2, 2000)}), rules).error() ==
          session::RoundError::OUT_OF_RANGE);
    CHECK(session::encode_round_payload(make_payload(5, {make_team(3, 1), make_team(2, 1)}), rules).error() ==
          session::RoundError::NOT_SORTED);

    const session::RoundActionFrame active = held_frame(0, 1ULL);
    CHECK(session::encode_round_payload(make_payload(5, {make_team(2, 0, {active})}), rules).error() ==
          session::RoundError::OUT_OF_RANGE);
    CHECK(session::encode_round_payload(make_payload(5, {make_team(2, 2, {held_frame(2, 1ULL)})}), rules).error() ==
          session::RoundError::OUT_OF_RANGE);
    CHECK(session::encode_round_payload(make_payload(5, {make_team(2, 3, {held_frame(1, 1ULL), held_frame(1, 2ULL)})}),
                                        rules)
              .error() == session::RoundError::NOT_SORTED);
    CHECK(session::encode_round_payload(make_payload(5, {make_team(2, 1, {session::RoundActionFrame{}})}), rules)
              .error() == session::RoundError::NON_CANONICAL);
    CHECK(
        session::encode_round_payload(make_payload(5, {make_team(2, 1, {held_frame(0, 0ULL, 1ULL)})}), rules).error() ==
        session::RoundError::OUT_OF_RANGE);
    CHECK(session::encode_round_payload(make_payload(5, {make_team(2, 1, {held_frame(0, std::uint64_t{1} << 60)})}),
                                        rules)
              .error() == session::RoundError::OUT_OF_RANGE);
    session::RoundActionFrame bad_repeat;
    bad_repeat.repeated = {std::uint64_t{1} << 60, 0};
    CHECK(session::encode_round_payload(make_payload(5, {make_team(2, 1, {bad_repeat})}), rules).error() ==
          session::RoundError::OUT_OF_RANGE);

    session::RoundValidation tiny_rules = rules;
    tiny_rules.max_payload_bytes = 5;
    CHECK(session::encode_round_payload(make_payload(5), tiny_rules).error() == session::RoundError::PAYLOAD_TOO_LARGE);
    tiny_rules.max_payload_bytes = 8;
    CHECK(session::encode_round_payload(make_payload(5, {make_team(2, 1)}), tiny_rules).error() ==
          session::RoundError::PAYLOAD_TOO_LARGE);
    tiny_rules.max_payload_bytes = 12;
    CHECK(session::encode_round_payload(make_payload(5, {make_team(2, 1, {active})}), tiny_rules).error() ==
          session::RoundError::PAYLOAD_TOO_LARGE);

    const session::RoundValidation full_rules = owner_rules(5, 1, 128);
    const session::RoundPayload valid = make_payload(5, {make_team(2, 4, {rich_frame(1)})});
    const auto bytes = session::encode_round_payload(valid, full_rules);
    REQUIRE(bytes.has_value());

    CHECK(session::decode_round_payload(std::span(*bytes).first(3), full_rules).error() ==
          session::RoundError::BAD_LENGTH);
    CHECK(session::decode_round_payload(*bytes, tiny_rules).error() == session::RoundError::PAYLOAD_TOO_LARGE);

    std::vector<std::uint8_t> bad_version = *bytes;
    bad_version[0] = 99;
    CHECK(session::decode_round_payload(bad_version, full_rules).error() == session::RoundError::BAD_VERSION);

    std::vector<std::uint8_t> bad_round = *bytes;
    bad_round[1] = 6;
    CHECK(session::decode_round_payload(bad_round, full_rules).error() == session::RoundError::WRONG_ROUND);

    std::vector<std::uint8_t> bad_team_count = *bytes;
    bad_team_count[5] = 7;
    CHECK(session::decode_round_payload(bad_team_count, full_rules).error() == session::RoundError::OUT_OF_RANGE);

    CHECK(session::decode_round_payload(std::span(*bytes).first(8), full_rules).error() ==
          session::RoundError::BAD_LENGTH);

    std::vector<std::uint8_t> bad_entry_count = *bytes;
    bad_entry_count[9] = 9;
    CHECK(session::decode_round_payload(bad_entry_count, full_rules).error() == session::RoundError::OUT_OF_RANGE);

    std::vector<std::uint8_t> bad_team_owner = *bytes;
    bad_team_owner[6] = 1;
    CHECK(session::decode_round_payload(bad_team_owner, full_rules).error() == session::RoundError::UNAUTHORIZED_TEAM);

    CHECK(session::decode_round_payload(std::span(*bytes).first(12), full_rules).error() ==
          session::RoundError::BAD_LENGTH);

    std::vector<std::uint8_t> trailing = *bytes;
    trailing.push_back(0);
    CHECK(session::decode_round_payload(trailing, full_rules).error() == session::RoundError::TRAILING_BYTES);

    std::vector<std::uint8_t> zero_mask = *bytes;
    zero_mask[13] = 0;
    CHECK(session::decode_round_payload(zero_mask, full_rules).error() == session::RoundError::NON_CANONICAL);

    std::vector<std::uint8_t> bad_index = *bytes;
    bad_index[11] = 5;
    CHECK(session::decode_round_payload(bad_index, full_rules).error() == session::RoundError::OUT_OF_RANGE);

    std::vector<std::uint8_t> non_canonical = *bytes;
    for (std::size_t at = 14; at < 22; ++at) {
        non_canonical[at] = 0;
    }
    CHECK(session::decode_round_payload(non_canonical, full_rules).error() == session::RoundError::NON_CANONICAL);

    std::vector<std::uint8_t> bad_flags = *bytes;
    bad_flags[bad_flags.size() - 13] = 0x80U;
    CHECK(session::decode_round_payload(bad_flags, full_rules).error() == session::RoundError::OUT_OF_RANGE);

    CHECK(session::decode_round_payload(*bytes, owner_rules(5, 1, 60)).error() == session::RoundError::OUT_OF_RANGE);

    const session::RoundPayload two_frames =
        make_payload(5, {make_team(2, 4, {elapsed_frame(1, 0), elapsed_frame(2, 0)})});
    auto dup_frame = session::encode_round_payload(two_frames, full_rules).value();
    dup_frame[18] = 1;
    CHECK(session::decode_round_payload(dup_frame, full_rules).error() == session::RoundError::NOT_SORTED);

    for (const std::size_t len : {std::size_t{15}, std::size_t{23}, std::size_t{31}, std::size_t{39}, std::size_t{47},
                                  std::size_t{55}, std::size_t{59}, std::size_t{65}}) {
        CHECK(session::decode_round_payload(std::span(*bytes).first(len), full_rules).error() ==
              session::RoundError::BAD_LENGTH);
    }

    // Frame elapsed bounds reject negative and over-limit values symmetrically.
    for (const std::int32_t ok : {std::int32_t{0}, session::ROUND_MAX_FRAME_ELAPSED}) {
        const session::RoundPayload elapsed_valid = make_payload(5, {make_team(2, 4, {elapsed_frame(0, ok)})});
        const auto encoded = session::encode_round_payload(elapsed_valid, full_rules);
        REQUIRE(encoded.has_value());
        CHECK(session::decode_round_payload(*encoded, full_rules) == elapsed_valid);
    }

    const session::RoundPayload consecutive =
        make_payload(5, {make_team(2, 4,
                                   {elapsed_frame(0, session::ROUND_MAX_FRAME_ELAPSED), elapsed_frame(1, 0),
                                    elapsed_frame(2, session::ROUND_MAX_FRAME_ELAPSED)})});
    const auto consecutive_bytes = session::encode_round_payload(consecutive, full_rules);
    REQUIRE(consecutive_bytes.has_value());
    CHECK(session::decode_round_payload(*consecutive_bytes, full_rules) == consecutive);

    const auto elapsed_template =
        session::encode_round_payload(make_payload(5, {make_team(2, 4, {elapsed_frame(0, 0)})}), full_rules).value();
    for (const std::int32_t bad : {std::numeric_limits<std::int32_t>::min(), -1, session::ROUND_MAX_FRAME_ELAPSED + 1,
                                   std::numeric_limits<std::int32_t>::max()}) {
        const session::RoundPayload invalid = make_payload(5, {make_team(2, 4, {elapsed_frame(0, bad)})});
        CHECK(session::encode_round_payload(invalid, full_rules).error() == session::RoundError::OUT_OF_RANGE);

        std::vector<std::uint8_t> tampered = elapsed_template;
        const auto raw = static_cast<std::uint32_t>(bad);
        tampered[14] = static_cast<std::uint8_t>(raw);
        tampered[15] = static_cast<std::uint8_t>(raw >> 8);
        tampered[16] = static_cast<std::uint8_t>(raw >> 16);
        tampered[17] = static_cast<std::uint8_t>(raw >> 24);
        CHECK(session::decode_round_payload(tampered, full_rules).error() == session::RoundError::OUT_OF_RANGE);
    }
}

TEST_CASE("round wire messages encode, decode and reject malformed frames", "[round][messages]") {
    const sha256::Digest hash = sha256::digest(std::vector<std::uint8_t>{1, 2, 3});
    const session::CommitMessage commit{.round = 12, .hash = hash};
    const auto commit_bytes = session::encode_commit(commit);
    CHECK(std::get<session::CommitMessage>(session::decode_round_message(commit_bytes).value()) == commit);
    CHECK(session::decode_round_message(std::span(commit_bytes).first(10)).error() == session::RoundError::BAD_LENGTH);

    const session::CloseListMessage close{.round = 12,
                                          .entries = {{.peer = 0, .hash = hash}, {.peer = 2, .hash = hash}}};
    const auto close_bytes = session::encode_close_list(close, 3);
    REQUIRE(close_bytes.has_value());
    CHECK(std::get<session::CloseListMessage>(session::decode_round_message(*close_bytes, 3).value()) == close);

    CHECK(session::encode_close_list(close, 1).error() == session::RoundError::OUT_OF_RANGE);
    CHECK(session::encode_close_list({.round = 12, .entries = {{.peer = 3, .hash = hash}}}, 3).error() ==
          session::RoundError::OUT_OF_RANGE);
    CHECK(
        session::encode_close_list({.round = 12, .entries = {{.peer = 2, .hash = hash}, {.peer = 1, .hash = hash}}}, 3)
            .error() == session::RoundError::NOT_SORTED);
    CHECK(session::decode_round_message(std::span(*close_bytes).first(4), 3).error() ==
          session::RoundError::BAD_LENGTH);
    CHECK(session::decode_round_message(std::span(*close_bytes).first(close_bytes->size() - 1), 3).error() ==
          session::RoundError::BAD_LENGTH);

    std::vector<std::uint8_t> close_too_many = *close_bytes;
    close_too_many[6] = 4;
    CHECK(session::decode_round_message(close_too_many, 3).error() == session::RoundError::OUT_OF_RANGE);

    std::vector<std::uint8_t> close_bad_peer = *close_bytes;
    close_bad_peer[7] = 5;
    CHECK(session::decode_round_message(close_bad_peer, 3).error() == session::RoundError::OUT_OF_RANGE);

    std::vector<std::uint8_t> close_unsorted = *close_bytes;
    close_unsorted[7] = 2;
    CHECK(session::decode_round_message(close_unsorted, 3).error() == session::RoundError::NOT_SORTED);

    const session::PeerLeftMessage left{.round = 12, .peer = 1, .fault = session::RoundPeerFault::HASH_MISMATCH};
    const auto left_bytes = session::encode_peer_left(left, 3);
    REQUIRE(left_bytes.has_value());
    CHECK(std::get<session::PeerLeftMessage>(session::decode_round_message(*left_bytes, 3).value()) == left);
    CHECK(session::encode_peer_left({.round = 12, .peer = 3, .fault = session::RoundPeerFault::INVALID_REVEAL}, 3)
              .error() == session::RoundError::OUT_OF_RANGE);
    CHECK(session::encode_peer_left({.round = 12, .peer = 1, .fault = static_cast<session::RoundPeerFault>(0)}, 3)
              .error() == session::RoundError::OUT_OF_RANGE);
    CHECK(session::decode_round_message(std::span(*left_bytes).first(6), 3).error() == session::RoundError::BAD_LENGTH);

    std::vector<std::uint8_t> bad_left = *left_bytes;
    bad_left[7] = 9;
    CHECK(session::decode_round_message(bad_left, 3).error() == session::RoundError::OUT_OF_RANGE);
    std::vector<std::uint8_t> bad_left_peer = *left_bytes;
    bad_left_peer[6] = 9;
    CHECK(session::decode_round_message(bad_left_peer, 3).error() == session::RoundError::OUT_OF_RANGE);

    CHECK(session::decode_round_message(std::vector<std::uint8_t>{1}).error() == session::RoundError::BAD_LENGTH);
    CHECK(session::decode_round_message(std::vector<std::uint8_t>(session::FRAME_CAPACITY + 1, 1)).error() ==
          session::RoundError::BAD_LENGTH);
    CHECK(session::decode_round_message(std::vector<std::uint8_t>{2, 1}).error() == session::RoundError::BAD_VERSION);
    CHECK(session::decode_round_message(std::vector<std::uint8_t>{1, 99}).error() == session::RoundError::BAD_KIND);

    const session::RoundFinalMessage final_msg{
        .round = 12, .verified = {0, 2}, .left = {{.peer = 1, .fault = session::RoundPeerFault::HASH_MISMATCH}}};
    const auto final_bytes = session::encode_round_final(final_msg, 3);
    REQUIRE(final_bytes.has_value());
    CHECK(std::get<session::RoundFinalMessage>(session::decode_round_message(*final_bytes, 3).value()) == final_msg);

    CHECK(session::encode_round_final({.round = 12, .verified = {0, 1, 2, 3}, .left = {}}, 3).error() ==
          session::RoundError::OUT_OF_RANGE);
    CHECK(session::encode_round_final({.round = 12,
                                       .verified = {},
                                       .left = {{.peer = 0, .fault = session::RoundPeerFault::DISCONNECTED},
                                                {.peer = 1, .fault = session::RoundPeerFault::DISCONNECTED},
                                                {.peer = 2, .fault = session::RoundPeerFault::DISCONNECTED},
                                                {.peer = 3, .fault = session::RoundPeerFault::DISCONNECTED}}},
                                      3)
              .error() == session::RoundError::OUT_OF_RANGE);
    CHECK(session::encode_round_final({.round = 12, .verified = {3}, .left = {}}, 3).error() ==
          session::RoundError::OUT_OF_RANGE);
    CHECK(session::encode_round_final({.round = 12, .verified = {2, 1}, .left = {}}, 3).error() ==
          session::RoundError::NOT_SORTED);
    CHECK(session::encode_round_final(
              {.round = 12, .verified = {1}, .left = {{.peer = 1, .fault = session::RoundPeerFault::DISCONNECTED}}}, 3)
              .error() == session::RoundError::OUT_OF_RANGE);
    CHECK(session::encode_round_final(
              {.round = 12, .verified = {}, .left = {{.peer = 3, .fault = session::RoundPeerFault::DISCONNECTED}}}, 3)
              .error() == session::RoundError::OUT_OF_RANGE);
    CHECK(session::encode_round_final({.round = 12,
                                       .verified = {},
                                       .left = {{.peer = 2, .fault = session::RoundPeerFault::DISCONNECTED},
                                                {.peer = 1, .fault = session::RoundPeerFault::DISCONNECTED}}},
                                      3)
              .error() == session::RoundError::NOT_SORTED);
    CHECK(session::encode_round_final({.round = 12,
                                       .verified = {},
                                       .left = {{.peer = 1, .fault = session::RoundPeerFault::DISCONNECTED},
                                                {.peer = 1, .fault = session::RoundPeerFault::DISCONNECTED}}},
                                      3)
              .error() == session::RoundError::NOT_SORTED);
    CHECK(session::encode_round_final(
              {.round = 12, .verified = {}, .left = {{.peer = 1, .fault = static_cast<session::RoundPeerFault>(0)}}}, 3)
              .error() == session::RoundError::OUT_OF_RANGE);
    CHECK(session::decode_round_message(std::span(*final_bytes).first(4), 3).error() ==
          session::RoundError::BAD_LENGTH);
    CHECK(session::decode_round_message(std::span(*final_bytes).first(7), 3).error() ==
          session::RoundError::BAD_LENGTH);
    CHECK(session::decode_round_message(std::span(*final_bytes).first(final_bytes->size() - 1), 3).error() ==
          session::RoundError::BAD_LENGTH);

    std::vector<std::uint8_t> final_too_many_verified = *final_bytes;
    final_too_many_verified.at(6) = 4;
    CHECK(session::decode_round_message(final_too_many_verified, 3).error() == session::RoundError::BAD_LENGTH);
    std::vector<std::uint8_t> final_short_verified = *final_bytes;
    final_short_verified.at(6) = 3;
    final_short_verified.resize(10);
    CHECK(session::decode_round_message(final_short_verified, 3).error() == session::RoundError::BAD_LENGTH);
    std::vector<std::uint8_t> final_bad_verified = *final_bytes;
    final_bad_verified.at(7) = 5;
    CHECK(session::decode_round_message(final_bad_verified, 3).error() == session::RoundError::OUT_OF_RANGE);
    std::vector<std::uint8_t> final_unsorted_verified = *final_bytes;
    final_unsorted_verified.at(7) = 2;
    CHECK(session::decode_round_message(final_unsorted_verified, 3).error() == session::RoundError::NOT_SORTED);
    std::vector<std::uint8_t> final_overlap = *final_bytes;
    final_overlap.at(10) = 0;
    CHECK(session::decode_round_message(final_overlap, 3).error() == session::RoundError::OUT_OF_RANGE);
    std::vector<std::uint8_t> final_bad_fault = *final_bytes;
    final_bad_fault.at(11) = 9;
    CHECK(session::decode_round_message(final_bad_fault, 3).error() == session::RoundError::OUT_OF_RANGE);
    const auto two_left =
        session::encode_round_final({.round = 12,
                                     .verified = {},
                                     .left = {{.peer = 0, .fault = session::RoundPeerFault::DISCONNECTED},
                                              {.peer = 2, .fault = session::RoundPeerFault::DISCONNECTED}}},
                                    3)
            .value();
    CHECK(std::get<session::RoundFinalMessage>(session::decode_round_message(two_left, 3).value()).left.size() == 2);
    std::vector<std::uint8_t> final_bad_left_peer = two_left;
    final_bad_left_peer.at(8) = 5;
    CHECK(session::decode_round_message(final_bad_left_peer, 3).error() == session::RoundError::OUT_OF_RANGE);
    std::vector<std::uint8_t> final_unsorted_left = two_left;
    final_unsorted_left.at(8) = 2;
    CHECK(session::decode_round_message(final_unsorted_left, 3).error() == session::RoundError::NOT_SORTED);
    std::vector<std::uint8_t> final_too_many_left = two_left;
    final_too_many_left.at(7) = 4;
    CHECK(session::decode_round_message(final_too_many_left, 3).error() == session::RoundError::BAD_LENGTH);
    CHECK(session::encode_round_final({.round = 12, .verified = {}, .left = {}}, 0).error() ==
          session::RoundError::OUT_OF_RANGE);
    CHECK(session::encode_round_final({.round = 12, .verified = {}, .left = {}}, session::MAX_PEERS + 1).error() ==
          session::RoundError::OUT_OF_RANGE);
    CHECK(session::encode_round_final({.round = 12, .verified = {}, .left = {}}, 64).error() ==
          session::RoundError::OUT_OF_RANGE);
    CHECK(session::decode_round_message(*final_bytes, 0).error() == session::RoundError::OUT_OF_RANGE);
    CHECK(session::decode_round_message(*final_bytes, session::MAX_PEERS + 1).error() ==
          session::RoundError::OUT_OF_RANGE);
    CHECK(session::decode_round_message(*final_bytes, 64).error() == session::RoundError::OUT_OF_RANGE);
}

TEST_CASE("round reveals chunk within 1,017 bytes and reassemble strictly", "[round][messages]") {
    const session::RoundNonce nonce = make_nonce(42);

    for (const std::size_t size :
         {std::size_t{0}, session::ROUND_MAX_CHUNK_DATA_SIZE - session::ROUND_ENVELOPE_HEADER_SIZE,
          session::ROUND_MAX_CHUNK_DATA_SIZE, std::size_t{4500}}) {
        std::vector<std::uint8_t> payload(size);
        for (std::size_t index = 0; index < size; ++index) {
            payload[index] = static_cast<std::uint8_t>(index * 31U + 7U);
        }

        const auto chunks = session::chunk_round_reveal(9, nonce, payload);
        REQUIRE(chunks.has_value());
        for (const auto& chunk : *chunks) {
            CHECK(chunk.size() <= session::FRAME_CAPACITY);
        }

        session::RevealReassembler reassembler(9);
        std::optional<session::RevealEnvelope> assembled;
        for (std::size_t offset = chunks->size(); offset > 0; --offset) {
            const auto decoded = session::decode_round_message(chunks->at(offset - 1));
            REQUIRE(decoded.has_value());
            const auto& chunk = std::get<session::RevealChunkMessage>(*decoded);
            const auto step = reassembler.push(chunk);
            REQUIRE(step.has_value());
            if (*step) {
                assembled = *step;
            }
        }

        REQUIRE(assembled.has_value());
        CHECK(assembled.value().nonce == nonce);
        CHECK(assembled.value().payload == payload);
        CHECK(reassembler.received_chunks() == reassembler.total_chunks());
    }

    const std::vector<std::uint8_t> too_big(session::ROUND_MAX_PAYLOAD_SIZE + 1, 0);
    CHECK(session::encode_reveal_envelope(nonce, too_big).error() == session::RoundError::PAYLOAD_TOO_LARGE);
    const std::vector<std::uint8_t> small_payload{1, 2, 3, 4};
    const auto small_envelope = session::encode_reveal_envelope(nonce, small_payload);
    REQUIRE(small_envelope.has_value());
    const auto decoded_small = session::decode_reveal_envelope(*small_envelope);
    REQUIRE(decoded_small.has_value());
    CHECK(decoded_small->nonce == nonce);
    CHECK(decoded_small->payload == small_payload);
    CHECK(session::chunk_round_reveal(9, nonce, too_big).error() == session::RoundError::PAYLOAD_TOO_LARGE);
    CHECK(session::decode_reveal_envelope(std::vector<std::uint8_t>(4, 0)).error() == session::RoundError::BAD_LENGTH);
    CHECK(session::decode_reveal_envelope(std::vector<std::uint8_t>(session::ROUND_MAX_ENVELOPE_SIZE + 1, 0)).error() ==
          session::RoundError::PAYLOAD_TOO_LARGE);
    std::vector<std::uint8_t> mismatched_envelope(session::ROUND_ENVELOPE_HEADER_SIZE + 2, 0);
    mismatched_envelope[session::ROUND_NONCE_SIZE] = 5;
    CHECK(session::decode_reveal_envelope(mismatched_envelope).error() == session::RoundError::BAD_LENGTH);

    const auto chunks = session::chunk_round_reveal(9, nonce, std::vector<std::uint8_t>(1200, 3)).value();
    REQUIRE(chunks.size() == 2);
    const auto first_chunk = std::get<session::RevealChunkMessage>(session::decode_round_message(chunks[0]).value());
    const auto second_chunk = std::get<session::RevealChunkMessage>(session::decode_round_message(chunks[1]).value());

    CHECK(session::decode_round_message(std::span(chunks[0]).first(10)).error() == session::RoundError::BAD_LENGTH);
    CHECK(session::decode_round_message(std::span(chunks[0]).first(chunks[0].size() - 1)).error() ==
          session::RoundError::BAD_LENGTH);

    session::RevealChunkMessage bad_total = first_chunk;
    bad_total.total_size = 10;
    CHECK(session::encode_reveal_chunk(bad_total).error() == session::RoundError::BAD_CHUNK);
    session::RevealChunkMessage huge_total = first_chunk;
    huge_total.total_size = static_cast<std::uint32_t>(session::ROUND_MAX_ENVELOPE_SIZE + 1);
    CHECK(session::encode_reveal_chunk(huge_total).error() == session::RoundError::BAD_CHUNK);
    session::RevealChunkMessage bad_index = first_chunk;
    bad_index.chunk_index = 2;
    CHECK(session::encode_reveal_chunk(bad_index).error() == session::RoundError::BAD_CHUNK);
    session::RevealChunkMessage bad_count = first_chunk;
    bad_count.chunk_count = 3;
    CHECK(session::encode_reveal_chunk(bad_count).error() == session::RoundError::BAD_CHUNK);
    session::RevealChunkMessage bad_len = first_chunk;
    bad_len.data.pop_back();
    CHECK(session::encode_reveal_chunk(bad_len).error() == session::RoundError::BAD_CHUNK);

    std::vector<std::uint8_t> bad_chunk_wire = chunks[0];
    bad_chunk_wire[13] = 9;
    CHECK(session::decode_round_message(bad_chunk_wire).error() == session::RoundError::BAD_CHUNK);

    session::RevealReassembler reassembler(9);
    session::RevealChunkMessage wrong_round;
    wrong_round.round = 8;
    CHECK(reassembler.push(wrong_round).error() == session::RoundError::WRONG_ROUND);
    CHECK(reassembler.push(bad_len).error() == session::RoundError::BAD_CHUNK);
    REQUIRE(reassembler.push(first_chunk).has_value());
    CHECK(reassembler.push(first_chunk).error() == session::RoundError::DUPLICATE_CHUNK);

    session::RevealChunkMessage conflicting = second_chunk;
    conflicting.total_size = first_chunk.total_size - 10;
    conflicting.data.resize(conflicting.data.size() - 10);
    CHECK(reassembler.push(conflicting).error() == session::RoundError::BAD_CHUNK);

    reassembler.reset(10);
    CHECK(reassembler.received_chunks() == 0);
    CHECK(reassembler.total_chunks() == 0);

    // Oversized caller limits clamp to ROUND_MAX_PAYLOAD_SIZE without overflow.
    const std::size_t huge_limit = std::numeric_limits<std::size_t>::max();
    CHECK(session::chunk_round_reveal(11, nonce, too_big, huge_limit).error() ==
          session::RoundError::PAYLOAD_TOO_LARGE);
    CHECK(
        session::decode_reveal_envelope(std::vector<std::uint8_t>(session::ROUND_MAX_ENVELOPE_SIZE + 1, 0), huge_limit)
            .error() == session::RoundError::PAYLOAD_TOO_LARGE);
    CHECK(session::encode_reveal_chunk(huge_total, huge_limit).error() == session::RoundError::BAD_CHUNK);
    session::RevealReassembler clamped(huge_total.round, huge_limit);
    CHECK(clamped.push(huge_total).error() == session::RoundError::BAD_CHUNK);
}

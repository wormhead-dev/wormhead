// SPDX-License-Identifier: GPL-3.0-or-later
// A rejoin point as the host sends it (rejoin_point.h): every field there and
// back, a run of steps in a few bytes, and bytes that hold no point: of
// another form, cut short, with bytes after them, or with a value out of its
// range.
#include <wh/match_engine/network.hh>
#include <wh/match_engine/rejoin_point.hh>
#include <wh/math/fixed.hh>
#include <wh/protocol/session/session.hh>
#include <wh/sim/command.hh>
#include <wh/sim/state/local_input.hh>
#include <wh/sim/state/match_cursor.hh>

#include <catch2/catch_test_macros.hpp>

#include <cstddef>
#include <cstdint>
#include <iterator>
#include <optional>
#include <vector>

using namespace wh::match_engine;
namespace sim = wh::sim;
namespace math = wh::math;
namespace session = wh::protocol::session;

namespace {

// The point's fields that go to bytes, compared.
void check_same(const RejoinPoint& point, const RejoinPoint& other) {
    CHECK(point.steps == other.steps);
    CHECK(point.presence == other.presence);
    CHECK(point.players == other.players);
    CHECK(point.turn == other.turn);
    CHECK(point.quit == other.quit);
    CHECK(point.checks == other.checks);
    CHECK(point.move.turn == other.move.turn);
    CHECK(point.move.players == other.move.players);
    CHECK(point.move.scripts == other.move.scripts);
    CHECK(point.move.commits == other.move.commits);
    CHECK(point.move.reveals == other.move.reveals);
    CHECK(point.move.refused == other.move.refused);
    CHECK(point.move.sitting == other.move.sitting);
    CHECK(point.session == other.session);
}

// A point with every field set: three players, the second gone and back,
// the move's scripts, commits and reveals in part, and steps that repeat.
RejoinPoint full_point() {
    RejoinPoint point;
    point.session = {
        .expected = {400, 1, 27},
        .statuses = {session::PeerStatus::PLAYING, session::PeerStatus::PLAYING, session::PeerStatus::GONE}};
    point.presence.left_reason.at(2) = sim::LeaveReason::REASON_2;
    point.presence.in_match.at(0) = 1;
    point.presence.in_match.at(1) = 255;
    point.presence.connected.at(1) = 1;
    point.presence.leave_noted.at(2) = 1;
    point.presence.host_marks.at(0) = sim::HostMark::ELECTED;
    point.presence.host_marks.at(2) = sim::HostMark::CANNOT_HOST;
    point.presence.host = 0;
    point.presence.quit_waiting.at(5) = 3;
    point.presence.quit_queue_end = -128;
    point.presence.end_assumed = static_cast<sim::EndAssumption>(127);
    point.presence.in_match_before.at(12) = 1;
    point.presence.assumption_dropped_frame = 123456;
    point.players = 0b111;
    point.turn = 2500;
    point.quit = 0b100;
    point.checks.at(0) = {.frame = 2480, .checksum = 0xFFFFFFFFU};
    point.checks.at(7) = {.frame = 2440, .checksum = 0x12345678U};
    point.move.turn = 2500;
    point.move.players = 0b101;
    point.move.scripts.at(0) = HiddenScript{{{.id = sim::MessageId::WALK_LEFT, .payload = {1}, .size = 4}}, {}, {}};
    point.move.commits.at(0) = HiddenCommit{.check = 77, .digest = {1, 2, 3}};
    point.move.commits.at(2) = HiddenCommit{.check = 0x80000000U, .digest = {}};
    point.move.reveals.at(2) = {9, 8, 7, 6};
    point.move.refused = 0b1000;
    point.move.sitting = 0b10;

    sim::LocalInput keys;
    keys.team_replay_key = true;
    keys.manager_replay_key = true;
    keys.skip_key = true;
    keys.slowdown_ended = true;
    keys.queue_drained = false;
    keys.engine_frame_held = true;
    keys.display_ticks = -3;
    keys.cursor = sim::MatchCursor{.x = math::Fixed::from_raw(-65536), .y = math::Fixed::from_raw(0x7FFFFFFF)};
    keys.peers.present.at(0) = true;
    keys.peers.present.at(12) = true;
    keys.peers.playing.at(1) = true;
    keys.ends_after = 2U;
    const std::vector<sim::Command> commands{{.id = sim::MessageId::FIRE, .payload = {-1, 0, 0x7FFFFFFF}, .size = 9},
                                             {.id = static_cast<sim::MessageId>(-5), .payload = {}, .size = -1}};
    point.steps.assign(3, KeptStep{});
    point.steps.push_back({.commands = commands, .input = {}});
    point.steps.push_back({.commands = commands, .input = keys});
    point.steps.push_back({.commands = {}, .input = keys});
    point.steps.insert(point.steps.end(), 2, KeptStep{.commands = commands, .input = keys});
    return point;
}

// The bytes of a point with no session, no steps and a move of no one's:
// the move's thirteen players (a flag and a reveal's size each) and the
// steps' count last.
std::vector<std::uint8_t> empty_bytes() { return rejoin_point_bytes(RejoinPoint{}); }

constexpr std::size_t MOVE_PLAYERS_BYTES = 2 * NETWORK_PEERS;
// Where an empty point's presence begins: after the magic, the form and
// the session's two counts.
constexpr std::size_t PRESENCE_AT = 7;

// `bytes` with the byte at `at` replaced by `with`.
std::vector<std::uint8_t> replaced(std::vector<std::uint8_t> bytes, std::size_t at,
                                   const std::vector<std::uint8_t>& with) {
    const auto place = std::next(bytes.begin(), static_cast<std::ptrdiff_t>(at));
    bytes.insert(bytes.erase(place), with.begin(), with.end());
    return bytes;
}

// An empty point's bytes with its steps' count and steps given.
std::vector<std::uint8_t> with_steps(const std::vector<std::uint8_t>& steps) {
    std::vector<std::uint8_t> bytes = empty_bytes();
    bytes.pop_back();
    bytes.insert(bytes.end(), steps.begin(), steps.end());
    return bytes;
}

}  // namespace

TEST_CASE("a rejoin point goes to bytes and back, every field as it was", "[rejoin point]") {
    const RejoinPoint point = full_point();
    const std::vector<std::uint8_t> bytes = rejoin_point_bytes(point);
    const std::optional<RejoinPoint> back = rejoin_point_of(bytes);
    REQUIRE(back.has_value());
    check_same(point, back.value());
    CHECK(rejoin_point_bytes(back.value()) == bytes);

    const std::optional<RejoinPoint> empty = rejoin_point_of(empty_bytes());
    REQUIRE(empty.has_value());
    check_same(RejoinPoint{}, empty.value());
    // The presence's 88 bytes, the link's 3 and the move's 4 before its
    // players.
    CHECK(empty_bytes().size() == PRESENCE_AT + 88 + 3 + 2 * REALTIME_CHECKS_KEPT + 4 + MOVE_PLAYERS_BYTES + 1);
}

TEST_CASE("a run of the same step takes a few bytes", "[rejoin point]") {
    RejoinPoint point;
    sim::LocalInput keys;
    keys.peers.present.at(0) = true;
    point.steps.assign(
        100000, KeptStep{.commands = {{.id = sim::MessageId::WALK_RIGHT, .payload = {2}, .size = 4}}, .input = keys});
    const std::vector<std::uint8_t> bytes = rejoin_point_bytes(point);
    CHECK(bytes.size() < empty_bytes().size() + 24);
    const std::optional<RejoinPoint> back = rejoin_point_of(bytes);
    REQUIRE(back.has_value());
    CHECK(back.value().steps == point.steps);

    // A step's tag with neither keys nor commands is the step before again.
    const std::optional<RejoinPoint> again = rejoin_point_of(with_steps({2, 0, 0}));
    REQUIRE(again.has_value());
    CHECK(again.value().steps == std::vector<KeptStep>(2));
}

TEST_CASE("bytes of another form, cut short or with bytes after them hold no point", "[rejoin point]") {
    const std::vector<std::uint8_t> bytes = rejoin_point_bytes(full_point());

    for (std::size_t size = 0; size < bytes.size(); ++size) {
        CHECK_FALSE(rejoin_point_of(std::vector<std::uint8_t>(
                                        bytes.begin(), std::next(bytes.begin(), static_cast<std::ptrdiff_t>(size))))
                        .has_value());
    }

    std::vector<std::uint8_t> longer = bytes;
    longer.push_back(0);
    CHECK_FALSE(rejoin_point_of(longer).has_value());
    CHECK_FALSE(rejoin_point_of(replaced(bytes, 0, {'X'})).has_value());
    CHECK_FALSE(rejoin_point_of(replaced(bytes, 4, {2})).has_value());
    // A number of five bytes holds four bits in its last.
    CHECK_FALSE(rejoin_point_of(replaced(bytes, 4, {0xFF, 0xFF, 0xFF, 0xFF, 0x0F})).has_value());
    CHECK(rejoin_point_of(replaced(bytes, 4, {0x81, 0x80, 0x80, 0x80, 0x00})).has_value());
    CHECK_FALSE(rejoin_point_of(replaced(bytes, 4, {0x81, 0x80, 0x80, 0x80, 0x10})).has_value());
    CHECK_FALSE(rejoin_point_of(replaced(bytes, 4, {0x81, 0x80, 0x80, 0x80, 0x80, 0x00})).has_value());
}

TEST_CASE("bytes with a value out of its range hold no point", "[rejoin point]") {
    const std::vector<std::uint8_t> empty = empty_bytes();

    // The session's: more than the peers, a status past PLAYING or GONE.
    RejoinPoint player;
    player.session = {.expected = {1}, .statuses = {session::PeerStatus::PLAYING}};
    const std::vector<std::uint8_t> one = rejoin_point_bytes(player);
    REQUIRE(rejoin_point_of(one).has_value());
    CHECK_FALSE(rejoin_point_of(replaced(one, 5, {NETWORK_PEERS + 1})).has_value());
    CHECK_FALSE(rejoin_point_of(replaced(one, 8, {4})).has_value());
    CHECK_FALSE(rejoin_point_of(replaced(one, 8, {5})).has_value());

    // The presence's: a byte past 255, the host past a signed byte.
    CHECK_FALSE(rejoin_point_of(replaced(empty, PRESENCE_AT + 13, {0x80, 0x02})).has_value());
    CHECK_FALSE(rejoin_point_of(replaced(empty, PRESENCE_AT + 65, {0x80, 0x02})).has_value());
    CHECK_FALSE(rejoin_point_of(replaced(empty, PRESENCE_AT + 65, {0x81, 0x02})).has_value());

    // The move's: a flag that is neither script nor commit, a script whose
    // bytes hold none.
    const std::size_t move_player = empty.size() - 1 - MOVE_PLAYERS_BYTES;
    REQUIRE(rejoin_point_of(replaced(empty, move_player, {1, 4, 0, 0, 0, 0})).has_value());
    CHECK_FALSE(rejoin_point_of(replaced(empty, move_player, {4})).has_value());
    CHECK_FALSE(rejoin_point_of(replaced(empty, move_player, {1, 3, 0, 0, 0})).has_value());

    // The steps': more than the most, a run of none or past the count, a tag
    // of another kind, too many commands or words, keys whose peers or
    // command index is out of range.
    CHECK_FALSE(rejoin_point_of(with_steps({0xFF, 0xFF, 0xFF, 0xFF, 0x0F})).has_value());
    CHECK_FALSE(rejoin_point_of(with_steps({1, 4, 0})).has_value());
    CHECK_FALSE(rejoin_point_of(with_steps({1, 4, 2})).has_value());
    CHECK_FALSE(rejoin_point_of(with_steps({1, 8})).has_value());
    CHECK_FALSE(rejoin_point_of(with_steps({1, 2, 0x81, 0x40})).has_value());
    CHECK(rejoin_point_of(with_steps({1, 2, 1, 0, 0, 1, 0})).has_value());
    CHECK_FALSE(rejoin_point_of(with_steps({1, 2, 1, 0, 0, 0x81, 0x08})).has_value());
    CHECK_FALSE(rejoin_point_of(with_steps({1, 2, 2, 0, 0, 0})).has_value());
    CHECK(rejoin_point_of(with_steps({1, 1, 0, 2, 0xFF, 0x3F, 0})).has_value());
    CHECK_FALSE(rejoin_point_of(with_steps({1, 1, 0, 2, 0x80, 0x40, 0})).has_value());
    CHECK(rejoin_point_of(with_steps({1, 1, 0x80, 2, 0, 0, 0x80, 0x20})).has_value());
    CHECK_FALSE(rejoin_point_of(with_steps({1, 1, 0x80, 2, 0, 0, 0x81, 0x20})).has_value());
}

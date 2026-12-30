// SPDX-License-Identifier: GPL-3.0-or-later
// wh::match_engine::write_recording on a match the test sets up and plays:
// the map descriptor and the header WA.exe would write for its setup come
// back byte for byte, and the body is the match's commands in the
// recording's stream; a header write_header refuses is refused, and so is a
// command the body cannot carry. A match with WORMHEAD rules is written in
// WORMHEAD's own format, with the rules and the commands of its rounds.
#include <wh/match_engine/recording.hh>
#include <wh/match_engine/step_feed.hh>
#include <wh/match_setup/replay_request.hh>
#include <wh/protocol/commands.hh>
#include <wh/protocol/wagame.hh>
#include <wh/protocol/wagame_header.hh>
#include <wh/sim/messages/round_messages.hh>
#include <wh/sim/state/round_gate.hh>
#include <wh/sim/state/wormhead_rules.hh>

#include <support/own_recording.hh>
#include <support/synthetic_match.hh>

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <variant>
#include <vector>

namespace sim = wh::sim;
namespace wagame = wh::protocol::wagame;

namespace {

// Long enough for the first turn's keys.
constexpr std::size_t PLAYED_FRAMES = 700;

}  // namespace

TEST_CASE("a match's recording is written from its header and its commands", "[live][recording]") {
    const wh::testing::SyntheticMatch set_up;
    const sim::recording::Recording played =
        wh::testing::recorded_turns(set_up.built->state, set_up.built->settings, set_up.start_checksum, PLAYED_FRAMES);
    std::vector<sim::Command> recorded;

    for (const sim::recording::Step& step : played.steps) {
        recorded.insert(recorded.end(), step.commands.begin(), step.commands.end());
    }

    REQUIRE(std::ranges::any_of(recorded, [](const sim::Command& command) { return !command.payload.empty(); }));

    const wagame::Header header = wh::match_setup::header_from_request(wh::testing::offline_request().request, 0);
    // The file carries the map descriptor as it is given.
    const std::vector<std::uint8_t> map_descriptor{2, 0, 0, 0, 1, 2, 3, 4};
    const auto written = wh::match_engine::write_recording(header, map_descriptor, recorded);
    REQUIRE(written.has_value());
    const auto again = wagame::parse(written.value());
    REQUIRE(again.has_value());
    CHECK(again.value().container_format == header.container_format);
    CHECK(again.value().map_descriptor == map_descriptor);
    CHECK(again.value().header == wagame::write_header(header).value());
    CHECK(again.value().body ==
          wh::match_engine::encode_recording(recorded, wh::match_engine::recording_stream(header.prefix.logic_version))
              .value());

    // A prefix whose size is not the size written.
    wagame::Header wrong = header;
    ++wrong.prefix.size;
    const auto refused = wh::match_engine::write_recording(wrong, map_descriptor, recorded);
    REQUIRE_FALSE(refused.has_value());
    CHECK(std::get<wagame::HeaderWriteError>(refused.error()) == wagame::HeaderWriteError::PREFIX_SIZE);

    // A chat line whose text has no terminator, after the file's commands.
    constexpr std::size_t WORDS = wh::protocol::commands::Payload::CAPACITY / 4;
    sim::Command unterminated{.id = sim::MessageId::CHAT,
                              .payload = std::vector<std::int32_t>(WORDS, 0x79797979),
                              .size = static_cast<std::int32_t>(wh::protocol::commands::Payload::CAPACITY)};
    std::ranges::fill_n(unterminated.payload.begin(), 3, 0);  // the words before the text
    recorded.push_back(unterminated);
    const auto unwritten = wh::match_engine::write_recording(header, map_descriptor, recorded);
    REQUIRE_FALSE(unwritten.has_value());
    const auto& body_error = std::get<wagame::BodyEncodeError>(unwritten.error());
    CHECK(body_error.error == wh::protocol::commands::EncodeError::INVALID_PAYLOAD);
    CHECK(body_error.index == recorded.size() - 1);
}

TEST_CASE("a match with WORMHEAD rules is recorded with its rules and its rounds' commands", "[live][recording]") {
    auto request = wh::testing::offline_request().request;
    request.wormhead_rules = sim::WormheadRules{.turn_mode = sim::WormheadTurnMode::SIMULTANEOUS};
    const wagame::Header header = wh::match_setup::header_from_request(request, 0);
    REQUIRE(header.wormhead.has_value());
    const std::vector<std::uint8_t> map_descriptor{2, 0, 0, 0};
    std::vector<sim::Command> recorded{sim::open_round(0x05), sim::turn_time_up(2),
                                       sim::Command{.id = sim::MessageId::FRAME}};
    const auto written = wh::match_engine::write_recording(header, map_descriptor, recorded);
    REQUIRE(written.has_value());
    const auto file = wagame::parse(written.value());
    REQUIRE(file.has_value());
    CHECK(file.value().container_format == wagame::WORMHEAD_FORMAT);
    CHECK(file.value().map_descriptor == map_descriptor);
    CHECK(file.value().wormhead == header.wormhead);

    // The commands come back as the match took them.
    const auto summary = wagame::summarize(file.value());
    REQUIRE(summary.has_value());
    const auto body = wagame::decode_body(file.value().body, wagame::replay_stream(file.value(), summary.value()));
    REQUIRE(body.has_value());
    std::vector<sim::Command> again;
    for (const wagame::RecordedCommand& command : body.value()) {
        again.push_back(wh::match_engine::step_command(command.command));
    }

    CHECK(again == recorded);

    // A file WA.exe opens has no place for them.
    const wagame::Header original = wh::match_setup::header_from_request(wh::testing::offline_request().request, 0);
    const auto plain = wh::match_engine::write_recording(original, map_descriptor, recorded);
    REQUIRE(plain.has_value());
    CHECK_FALSE(wagame::parse(plain.value()).value().wormhead.has_value());
    CHECK(wagame::parse(plain.value()).value().body == std::vector<std::uint8_t>{2});

    // A command of WORMHEAD's own that has no opcode yet is not left out: the
    // file would play another match.
    recorded.insert(recorded.begin() + 1, sim::Command{.id = static_cast<sim::MessageId>(1099)});
    const auto refused = wh::match_engine::write_recording(header, map_descriptor, recorded);
    REQUIRE_FALSE(refused.has_value());
    const auto& body_error = std::get<wagame::BodyEncodeError>(refused.error());
    CHECK(body_error.error == wh::protocol::commands::EncodeError::NOT_CARRIED);
    CHECK(body_error.index == 1);

    // Rules no block can hold make no file.
    request.wormhead_rules->fog_of_war = sim::WormheadFogOfWarRule{.radius = 0};
    const auto unwritten =
        wh::match_engine::write_recording(wh::match_setup::header_from_request(request, 0), map_descriptor, {});
    REQUIRE_FALSE(unwritten.has_value());
    CHECK(std::get<wagame::HeaderWriteError>(unwritten.error()) == wagame::HeaderWriteError::WORMHEAD_PART);
}

TEST_CASE("a command longer than the protocol's payload keeps the words that fit", "[live][recording]") {
    constexpr std::size_t WORDS = wh::protocol::commands::Payload::CAPACITY / 4;
    std::vector<std::int32_t> words(WORDS + 8);
    for (std::size_t index = 0; index < words.size(); ++index) {
        words[index] = static_cast<std::int32_t>(index);
    }

    const sim::Command longer{
        .id = sim::MessageId::BLOB, .payload = words, .size = static_cast<std::int32_t>(words.size() * 4)};
    const wh::protocol::commands::Command wire = wh::match_engine::wire_command(longer);
    CHECK(wire.payload.word(0) == 0);
    CHECK(wire.payload.word(WORDS - 1) == static_cast<std::int32_t>(WORDS - 1));
    CHECK(wire.payload_size == words.size() * 4);
}

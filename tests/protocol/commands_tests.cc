// SPDX-License-Identifier: GPL-3.0-or-later
// wh::protocol::commands: hand-checked layouts of the commands that matter most,
// the encode-decode-encode identity over every opcode, version and mode,
// every truncation, and the documented quirks. Agreement with WA.exe itself
// was checked inside WA.exe.
#include <wh/protocol/commands.hh>
#include <wh/protocol/wagame.hh>

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <cstdint>
#include <random>
#include <string_view>
#include <utility>
#include <vector>

namespace commands = wh::protocol::commands;
using commands::Command;
using commands::Id;
using commands::Stream;
using Bytes = std::vector<std::uint8_t>;

namespace {

constexpr auto PROTOCOLS = std::to_array<std::int32_t>({-7, -2, -1, 0, 2, 3, 0x10, 0x11, 0x1C, 0x1D, 0x78, 0x79, 500});
constexpr auto FORMATS =
    std::to_array<std::int32_t>({0, 4, 5, 6, 0x0B, 0x0C, 0x0D, 0x0E, 0x0F, 0x10, 0x11, 0x12, 0x13, 0x14, 0x15});
constexpr auto MODES = std::to_array<std::int32_t>({-3, -2, -1, 0, 1, 5});

constexpr Stream NETWORK{.mode = 0, .protocol_version = 500, .format_version = 20};
constexpr Stream REPLAY{.mode = commands::REPLAY_FILE_MODE, .protocol_version = 500, .format_version = 20};

Command make(std::uint8_t opcode) {
    Command command;
    command.id = static_cast<Id>(opcode);
    return command;
}

Command make(Id id) { return make(static_cast<std::uint8_t>(id)); }

// The command's bytes, or empty when it is not written.
Bytes encoded(const Command& command, const Stream& stream, std::size_t capacity = 2048) {
    Bytes out(capacity, 0xEE);
    const auto length = commands::encode(command, stream, out);
    if (!length) {
        return {};
    }

    out.resize(*length);
    return out;
}

// Writes `text` and its terminator where chat commands keep their text.
void set_text(Command& command, std::string_view text) {
    const auto destination = command.payload.bytes().subspan(0x0C);
    std::ranges::transform(text, destination.begin(), [](char byte) { return static_cast<std::uint8_t>(byte); });
    destination[text.size()] = 0;
}

Command random_command(std::mt19937& rng, std::uint8_t opcode) {
    Command command = make(opcode);
    for (auto& byte : command.payload.bytes()) {
        byte = static_cast<std::uint8_t>(rng());
    }

    if (command.id == Id::CHAT) {
        const std::size_t length = rng() % 0x119;  // longer texts are cut, see the chat test
        for (std::size_t index = 0; index < length; ++index) {
            command.payload.bytes()[0x0C + index] = static_cast<std::uint8_t>(1 + rng() % 255);
        }

        command.payload.bytes()[0x0C + length] = 0;
    }

    if (opcode == 103 || opcode == 110 || opcode == 111 || opcode == 112) {
        command.payload.set_word(1, static_cast<std::int32_t>(rng() % 0x401));
    }

    return command;
}

}  // namespace

TEST_CASE("frame end, checksums and worm actions", "[commands]") {
    CHECK(encoded(make(Id::FRAME_END), NETWORK) == Bytes{2});
    Command checksum = make(Id::SYNC_CHECKSUM);
    checksum.payload.set_word(0, 0x01020304);
    checksum.payload.set_word(1, static_cast<std::int32_t>(0xA0B0C0D0u));
    CHECK(encoded(checksum, NETWORK) == Bytes{8, 4, 3, 2, 1, 0xD0, 0xC0, 0xB0, 0xA0});
    Command start = make(Id::START_CHECKSUM);
    start.payload.set_word(0, 0x01020304);
    CHECK(encoded(start, NETWORK) == Bytes{9, 4, 3, 2, 1});
    Command walk = make(30);
    walk.payload.set_word(0, 0x7F);
    CHECK(encoded(walk, NETWORK) == Bytes{30, 0x7F});

    const auto decoded = commands::decode(Bytes{8, 4, 3, 2, 1, 0xD0, 0xC0, 0xB0, 0xA0}, NETWORK);
    REQUIRE(decoded.has_value());
    CHECK(decoded->size == 9);
    CHECK(decoded->command.id == Id::SYNC_CHECKSUM);
    CHECK(decoded->command.payload_size == 8);
    CHECK(decoded->command.payload.word(0) == 0x01020304);
    CHECK(decoded->command.payload.word(1) == static_cast<std::int32_t>(0xA0B0C0D0u));
}

TEST_CASE("chat", "[commands]") {
    Command chat = make(Id::CHAT);
    chat.payload.set_word(0, 3);   // team
    chat.payload.set_word(1, -1);  // recipient
    chat.payload.set_word(2, 2);
    set_text(chat, "hi");
    // The network leaves the team out (the receiver takes the sender's slot).
    CHECK(encoded(chat, NETWORK) == Bytes{15, 0xFF, 2, 'h', 'i', 0});
    CHECK(encoded(chat, REPLAY) == Bytes{15, 3, 0xFF, 2, 'h', 'i', 0});

    auto decoded = commands::decode(Bytes{15, 0xFF, 2, 'h', 'i', 0}, Stream{.mode = 4});
    REQUIRE(decoded.has_value());
    CHECK(decoded->size == 6);
    CHECK(decoded->command.payload_size == 0x0D + 2);
    CHECK(decoded->command.payload.word(0) == 4);
    CHECK(decoded->command.payload.word(1) == -1);
    CHECK(decoded->command.payload.word(2) == 2);
    CHECK(std::ranges::equal(decoded->command.payload.bytes().subspan(0x0C, 3), Bytes{'h', 'i', 0}));

    // Replays before format 5 read the recipient byte as the team too.
    decoded = commands::decode(Bytes{15, 0xFF, 2, 'h', 'i', 0},
                               Stream{.mode = commands::REPLAY_FILE_MODE, .format_version = 4});
    REQUIRE(decoded.has_value());
    CHECK(decoded->command.payload.word(0) == 0xFF);
    CHECK(decoded->command.payload.word(1) == -1);

    // No terminator inside the input: more bytes are needed.
    CHECK(commands::decode(Bytes{15, 1, 2, 'h', 'i'}, NETWORK).error() == commands::DecodeError::NEED_MORE_BYTES);
    CHECK(commands::decode(Bytes{15, 1, 2}, NETWORK).error() == commands::DecodeError::NEED_MORE_BYTES);
    CHECK(commands::decode(Bytes{15, 1, 2}, REPLAY).error() == commands::DecodeError::NEED_MORE_BYTES);

    // Over 280 bytes: rejected on the network below protocol 3, otherwise
    // cut to 280 while the whole text is consumed.
    Bytes long_text{15, 1, 2};
    long_text.insert(long_text.end(), 300, 'x');
    long_text.push_back(0);
    const auto rejected = commands::decode(long_text, Stream{.mode = 0, .protocol_version = 2});
    CHECK(rejected.error() == commands::DecodeError::CHAT_TOO_LONG);
    CHECK(commands::original_result(rejected) == -2);
    decoded = commands::decode(long_text, Stream{.mode = 0, .protocol_version = 3});
    REQUIRE(decoded.has_value());
    CHECK(decoded->size == long_text.size());
    CHECK(decoded->command.payload_size == 0x118 + 0x0D);
    CHECK(decoded->command.payload.bytes()[0x0C + 0x118] == 0);
    decoded = commands::decode(long_text,
                               Stream{.mode = commands::REPLAY_FILE_MODE, .protocol_version = 2, .format_version = 4});
    REQUIRE(decoded.has_value());
    CHECK(decoded->size == long_text.size());

    // A text without terminator cannot be encoded.
    Command unterminated = make(Id::CHAT);
    std::ranges::fill(unterminated.payload.bytes().subspan(0x0C), std::uint8_t{'y'});
    Bytes out(4096);
    CHECK(commands::encode(unterminated, NETWORK, out).error() == commands::EncodeError::INVALID_PAYLOAD);
}

TEST_CASE("blobs", "[commands]") {
    Command blob = make(Id::BLOB);
    blob.payload.set_word(0, 2);
    blob.payload.set_word(1, 0x101);  // 257 bytes: opcode 0x71, length byte 0
    for (int index = 0; index < 0x101; ++index) {
        blob.payload.bytes()[8 + static_cast<std::size_t>(index)] = static_cast<std::uint8_t>(index);
    }

    const Bytes on_network = encoded(blob, Stream{.mode = 1, .protocol_version = 0x79});
    REQUIRE(on_network.size() == 0x101 + 2);
    CHECK(on_network[0] == 0x71);
    CHECK(on_network[1] == 0x00);
    CHECK(on_network[3] == 1);
    const Bytes in_file = encoded(blob, Stream{.mode = commands::REPLAY_FILE_MODE, .protocol_version = 0});
    REQUIRE(in_file.size() == 0x101 + 3);
    CHECK(in_file[0] == 0x71);
    CHECK(in_file[1] == 2);
    Bytes out(4096);
    CHECK(commands::encode(blob, Stream{.mode = 1, .protocol_version = 0x78}, out).error() ==
          commands::EncodeError::NOT_CARRIED);
    CHECK(out[0] == 112);

    auto decoded = commands::decode(on_network, Stream{.mode = 1, .protocol_version = 0x79});
    REQUIRE(decoded.has_value());
    CHECK(decoded->size == 0x103);
    CHECK(decoded->command.id == Id::BLOB);
    CHECK(decoded->command.payload.word(0) == 1);
    CHECK(decoded->command.payload.word(1) == 0x101);
    CHECK(decoded->command.payload_size == 0x109);
    decoded = commands::decode(
        in_file, Stream{.mode = commands::REPLAY_FILE_MODE, .protocol_version = 0, .format_version = 0x13});
    REQUIRE(decoded.has_value());
    CHECK(decoded->size == 0x104);
    CHECK(decoded->command.payload.word(0) == 2);

    // An empty blob wraps its opcode to 0x6F; one longer than the payload
    // holds cannot be encoded.
    blob.payload.set_word(1, 0);
    CHECK(encoded(blob, Stream{.mode = 0, .protocol_version = 0x79}).front() == 0x6F);
    blob.payload.set_word(1, 0x401);
    CHECK(commands::encode(blob, Stream{.mode = 0, .protocol_version = 0x79}, out).error() ==
          commands::EncodeError::INVALID_PAYLOAD);
    Command archived = make(103);
    archived.payload.set_word(1, 0x401);
    CHECK(commands::encode(archived, REPLAY, out).error() == commands::EncodeError::INVALID_PAYLOAD);
    // An archived blob longer than 0x400 is not a command.
    CHECK(commands::decode(Bytes{103, 1, 0x01, 0x04}, REPLAY).error() == commands::DecodeError::NOT_A_COMMAND);
}

TEST_CASE("quirks", "[commands]") {
    // 116 holds a signed 24-bit value.
    CHECK(commands::decode(Bytes{116, 1, 0xFE, 0xFF, 0xFF}, REPLAY)->command.payload.word(1) == -2);
    // 47 reads 0xFF as -1; 48 keeps 255.
    auto decoded = commands::decode(Bytes{47, 0x5A, 0xFF}, NETWORK);
    CHECK(decoded->command.payload.word(0) == 5);
    CHECK(decoded->command.payload.word(1) == 0x0A);
    CHECK(decoded->command.payload.word(2) == -1);
    CHECK(commands::decode(Bytes{48, 0x5A, 0xFF}, NETWORK)->command.payload.word(2) == 255);
    // Format 6 replays store the stream mode in place of the team byte they consume.
    decoded = commands::decode(Bytes{13, 7, 9},
                               Stream{.mode = commands::REPLAY_FILE_MODE, .protocol_version = 0, .format_version = 6});
    CHECK(decoded->size == 2);
    CHECK(decoded->command.payload.word(0) == -1);
    CHECK(decoded->command.payload.word(1) == 0x80);
    decoded = commands::decode(Bytes{13, 7, 9},
                               Stream{.mode = commands::REPLAY_FILE_MODE, .protocol_version = 0, .format_version = 7});
    CHECK(decoded->size == 2);
    CHECK(decoded->command.payload.word(0) == 7);
    decoded = commands::decode(
        Bytes{13, 7, 9}, Stream{.mode = commands::REPLAY_FILE_MODE, .protocol_version = 0, .format_version = 0x11});
    CHECK(decoded->size == 3);
    CHECK(decoded->command.payload.word(1) == 9);
    CHECK(commands::decode(Bytes{6, 7}, Stream{.mode = commands::ROUTED_REPLAY_MODE, .format_version = 6})
              ->command.payload.word(0) == commands::ROUTED_REPLAY_MODE);
    CHECK(commands::decode(Bytes{6, 7}, Stream{.mode = commands::ROUTED_REPLAY_MODE, .format_version = 7})
              ->command.payload.word(0) == 7);
    // Empty input asks for more; an empty output takes nothing.
    CHECK(commands::decode(Bytes{}, NETWORK).error() == commands::DecodeError::NEED_MORE_BYTES);
    CHECK(commands::encode(make(Id::FRAME_END), NETWORK, {}).error() == commands::EncodeError::NO_ROOM);
    // WA.exe's own result values.
    Bytes out(1);
    CHECK(commands::original_result(commands::encode(make(Id::SYNC_CHECKSUM), NETWORK, out)) == 0xFFFFFFFFu);
    CHECK(commands::original_result(commands::encode(make(14), NETWORK, out)) == 0u);
    CHECK(commands::original_result(commands::encode(make(Id::FRAME_END), NETWORK, out)) == 1u);
    CHECK(commands::original_result(commands::decode(Bytes{1}, NETWORK)) == 0);
    CHECK(commands::original_result(commands::decode(Bytes{8}, NETWORK)) == -1);
    CHECK(commands::original_result(commands::decode(Bytes{2}, NETWORK)) == 1);
}

TEST_CASE("only WORMHEAD's own replay files carry the commands of its rounds", "[commands]") {
    Stream own = REPLAY;
    own.format_version = wh::protocol::wagame::WORMHEAD_FORMAT;
    for (const auto& [id, opcode] :
         {std::pair{Id::OPEN_ROUND, std::uint8_t{240}}, std::pair{Id::TURN_TIME_UP, std::uint8_t{241}}}) {
        CAPTURE(opcode);
        Command command = make(id);
        command.payload.set_word(0, 5);
        CHECK(encoded(command, own) == Bytes{opcode, 5});
        const auto decoded = commands::decode(Bytes{opcode, 5}, own);
        REQUIRE(decoded.has_value());
        CHECK(decoded->size == 2);
        CHECK(decoded->command.id == id);
        CHECK(decoded->command.payload_size == 4);
        CHECK(decoded->command.payload.word(0) == 5);
        CHECK(commands::decode(Bytes{opcode}, own).error() == commands::DecodeError::NEED_MORE_BYTES);

        // Not a file WA.exe writes, and no network stream at any format.
        Stream network = own;
        network.mode = NETWORK.mode;
        for (const Stream& other : {REPLAY, NETWORK, network}) {
            CAPTURE(other.mode, other.format_version);
            Bytes out(8);
            CHECK(commands::encode(command, other, out).error() == commands::EncodeError::NOT_CARRIED);
            CHECK(commands::decode(Bytes{opcode, 5}, other).error() == commands::DecodeError::NOT_A_COMMAND);
        }
    }
}

TEST_CASE("encode, decode and encode again agree for every opcode, version and mode", "[commands]") {
    std::mt19937 rng(564);
    int round_trips = 0;

    for (unsigned opcode = 0; opcode < 256; ++opcode) {
        for (const std::int32_t protocol : PROTOCOLS) {
            for (const std::int32_t mode : MODES) {
                for (int sample = 0; sample < 3; ++sample) {
                    const Command command = random_command(rng, static_cast<std::uint8_t>(opcode));
                    const Stream write{.mode = mode,
                                       .protocol_version = protocol,
                                       .format_version = wh::protocol::wagame::WORMHEAD_FORMAT};
                    const Bytes first = encoded(command, write);
                    if (first.empty()) {
                        continue;
                    }

                    // Every capacity below the length leaves no room.
                    for (std::size_t capacity = 1; capacity < first.size() && capacity < 12; ++capacity) {
                        Bytes small(capacity);
                        CHECK(commands::encode(command, write, small).error() == commands::EncodeError::NO_ROOM);
                    }

                    for (const std::int32_t format : FORMATS) {
                        const Stream read{.mode = mode, .protocol_version = protocol, .format_version = format};
                        const auto decoded = commands::decode(first, read);
                        if (!decoded) {
                            continue;
                        }

                        CHECK(decoded->size <= first.size());

                        // Formats before 0x11 read some commands with an older
                        // layout; the current one round-trips exactly, and
                        // every shorter prefix asks for more bytes.
                        if (format < 0x11) {
                            continue;
                        }

                        CHECK(decoded->size == first.size());
                        CHECK(encoded(decoded->command, write) == first);

                        for (std::size_t prefix = 0; prefix < first.size(); ++prefix) {
                            CHECK(commands::decode(std::span(first).first(prefix), read).error() ==
                                  commands::DecodeError::NEED_MORE_BYTES);
                        }

                        ++round_trips;
                    }
                }
            }
        }
    }

    CHECK(round_trips > 10000);
}

TEST_CASE("arbitrary bytes decode to a documented outcome", "[commands]") {
    std::mt19937 rng(0x5EED);

    for (int iteration = 0; iteration < 20000; ++iteration) {
        Bytes bytes(rng() % 24);
        for (auto& byte : bytes) {
            byte = static_cast<std::uint8_t>(rng());
        }

        if (!bytes.empty() && rng() % 2 != 0) {
            bytes[0] = static_cast<std::uint8_t>(rng() % 0x75);
        }

        const Stream stream{.mode = MODES[rng() % std::size(MODES)],
                            .protocol_version = PROTOCOLS[rng() % std::size(PROTOCOLS)],
                            .format_version = FORMATS[rng() % std::size(FORMATS)]};
        const auto decoded = commands::decode(bytes, stream);
        if (decoded) {
            CHECK(decoded->size <= bytes.size());
            CHECK(decoded->command.payload_size <= commands::Payload::CAPACITY);
        }
    }
}

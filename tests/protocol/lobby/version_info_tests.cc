// SPDX-License-Identifier: GPL-3.0-or-later
// wh::protocol::lobby: the version blob's encoder and WA.exe's reading of it.
#include <wh/protocol/lobby/version_info.hh>

#include <support/bytes_text.hh>
#include <support/lobby.hh>

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstdint>
#include <limits>

namespace lobby = wh::protocol::lobby;
using wh::protocol::test::Bytes;
using wh::protocol::test::chained_blob;
using wh::protocol::test::hex;

TEST_CASE("the encoder writes WA.exe 3.8.1's records and chains the zeros", "[lobby][version]") {
    const lobby::VersionBlob blob = lobby::encode_version_info({});
    const Bytes expected =
        hex("5E E1 7E 69 02 02 05 7C 04 01 02 05 04 03 F4 01 01 0D 04 04 A7 99 58 D2 04 05 20 C8 4B 4A 19x00");

    CHECK(Bytes(blob.begin(), blob.end()) == expected);
}

TEST_CASE("the encoder leaves out the language when there is none and writes the country when there is one",
          "[lobby][version]") {
    const lobby::VersionBlob blob = lobby::encode_version_info({.language = std::nullopt,
                                                                .country = 0x4C50,
                                                                .address = 0x01020304,
                                                                .edition = lobby::Edition::CD,
                                                                .time_stamp = 9});

    const lobby::VersionRecord record = lobby::decode_version_info(blob);

    CHECK(record.tag0 == 1148);
    CHECK(record.language == -1);
    CHECK(record.country == 0x4C50);
    CHECK(record.version == 500);
    CHECK(record.address == 0x01020304);
    CHECK(record.build == 9);
    CHECK(record.build_high == 0);
    CHECK_FALSE(record.normalised);
}

TEST_CASE("the encoder's blob reads back", "[lobby][version]") {
    const lobby::VersionRecord record =
        lobby::decode_version_info(lobby::encode_version_info({.language = std::uint8_t{3}}));

    CHECK(record.tag0 == 1148);
    CHECK(record.language == 3);
    CHECK(record.country == 0);
    CHECK(record.version == 500);
    CHECK(record.address == 0);
    // The Steam edition, 1, plus the stamp rounded down to a multiple of 3.
    CHECK(record.build == 0x5FA8504B);
}

TEST_CASE("a blob whose first records are the version and the address is normalised", "[lobby][version]") {
    const auto blob = chained_blob(hex("04 03 F4 01 00 00 04 04 A7 99 58 D2"));

    const lobby::VersionRecord record = lobby::decode_version_info(blob);

    CHECK(record.normalised);
    CHECK(record.version == 500);
    CHECK(record.address == 0);
    CHECK(record.tag0 == -1);
    CHECK_FALSE(lobby::decode_version_info(chained_blob(hex("04 03 F4 01 00 00 02 00 7C 04 02 01 01 01"))).normalised);
}

TEST_CASE("the other record forms", "[lobby][version]") {
    SECTION("a 4-byte tag 0 and a 2-byte version") {
        const auto record = lobby::decode_version_info(chained_blob(hex("04 00 78 56 34 12 02 03 FE FF")));
        CHECK(record.tag0 == 0x12345678);
        CHECK(record.version == -2);
    }

    SECTION("a 2-byte language, and one past WA.exe's nine") {
        CHECK(lobby::decode_version_info(chained_blob(hex("02 02 08 00"))).language == 8);
        CHECK(lobby::decode_version_info(chained_blob(hex("02 02 09 00"))).language == -1);
        CHECK(lobby::decode_version_info(chained_blob(hex("01 02 09"))).language == -1);
    }

    SECTION("an 8-byte build") {
        const auto record = lobby::decode_version_info(chained_blob(hex("08 05 30 18 02 14 EB 51 E6 59")));
        CHECK(record.build == 0);
        CHECK(record.build_high == 0);
    }

    SECTION("lengths no tag takes, and tags no one knows, change nothing") {
        const auto record = lobby::decode_version_info(chained_blob(
            hex("03 00 01 01 01 03 01 01 01 01 03 02 01 01 01 03 03 01 01 01 03 04 01 01 01 03 05 01 01 01 01 09 01")));
        CHECK(record == lobby::VersionRecord{});
    }

    SECTION("a record of length -1 at the end reads the terminator as its tag") {
        CHECK(lobby::decode_version_info(chained_blob(hex("02 03 01 01 FF"))).version == 0x0101);
    }
}

TEST_CASE("blobs WA.exe reads as the defaults", "[lobby][version]") {
    const lobby::VersionRecord defaults;
    CHECK(defaults.version == std::numeric_limits<std::int32_t>::min());

    SECTION("too short for the magic") { CHECK(lobby::decode_version_info(hex("5E E1 7E")) == defaults); }

    SECTION("another magic") { CHECK(lobby::decode_version_info(hex("01 02 03 04 05")) == defaults); }

    SECTION("a chain link that does not move forward") {
        CHECK(lobby::decode_version_info(hex("5E E1 7E 69 FF 02 00 7C 04 00")) == defaults);
    }

    SECTION("a chain that steps past its terminator") {
        CHECK(lobby::decode_version_info(hex("5E E1 7E 69 09 02 01 7C 04 00")) == defaults);
    }

    SECTION("records that run past the end") {
        CHECK(lobby::decode_version_info(chained_blob(hex("04 03 F4 01"))) == defaults);
    }

    SECTION("a record whose length steps back") {
        CHECK(lobby::decode_version_info(chained_blob(hex("FE 03 F4 01"))) == defaults);
    }
}

TEST_CASE("an empty record list and a blob with no terminator", "[lobby][version]") {
    CHECK(lobby::decode_version_info(hex("5E E1 7E 69 01 00")) == lobby::VersionRecord{});
    CHECK(lobby::decode_version_info(hex("5E E1 7E 69 04 01 02 03")).language == 3);
}

TEST_CASE("the host's blob: the version and the peer's address first, then the player's other records",
          "[lobby][version]") {
    const lobby::VersionBlob client = lobby::encode_version_info({});
    // 127.0.0.1 as the socket's address holds it.
    constexpr std::uint32_t LOOPBACK = 0x0100007F;

    const lobby::VersionBlob host = lobby::host_version_blob(client, 500, LOOPBACK);

    CHECK(Bytes(host.begin(), host.end()) ==
          hex("5E E1 7E 69 05 04 03 F4 01 01 08 04 04 D8 99 58 D3 02 05 7C 04 01 02 07 04 05 20 C8 4B 4A 19x00"));
    const lobby::VersionRecord record = lobby::decode_version_info(host);
    CHECK(record.normalised);
    CHECK(record.version == 500);
    CHECK(record.address == LOOPBACK);
    CHECK(record.tag0 == 1148);
    CHECK(record.language == 0);
    CHECK(record.build == 0x5FA8504B);

    SECTION("with no address the player's own address record stays") {
        const lobby::VersionBlob kept = lobby::host_version_blob(client, 499, 0);
        CHECK(kept == chained_blob(hex("04 03 F3 01 00 00 02 00 7C 04 01 02 00 04 04 A7 99 58 D2 04 05 20 C8 4B 4A")));
        CHECK_FALSE(lobby::decode_version_info(kept).normalised);
    }
}

TEST_CASE("the host's blob keeps the records that fit 48 bytes", "[lobby][version]") {
    const Bytes record = hex("04 05 11 11 11 11");
    Bytes records;

    for (int copy = 0; copy < 7; ++copy) {
        records.insert(records.end(), record.begin(), record.end());
    }

    const lobby::VersionBlob client = chained_blob(records);

    Bytes five = hex("04 03 F4 01 00 00 04 04 A6 99 58 D2");
    Bytes six = hex("04 03 F4 01 00 00");

    for (int copy = 0; copy < 6; ++copy) {
        if (copy < 5) {
            five.insert(five.end(), record.begin(), record.end());
        }

        six.insert(six.end(), record.begin(), record.end());
    }

    CHECK(lobby::host_version_blob(client, 500, 1) == chained_blob(five));
    CHECK(lobby::host_version_blob(client, 500, 0) == chained_blob(six));
}

TEST_CASE("the host's blob of an older build or a blob it cannot read", "[lobby][version]") {
    lobby::VersionBlob legacy{};
    const Bytes short_form = hex("6B F8 96 40 07");
    std::ranges::copy(short_form, legacy.begin());

    CHECK(lobby::host_version_blob(legacy, 500, 0) == chained_blob(hex("04 03 F4 01 00 00 02 00 07 00")));
    CHECK(lobby::decode_version_info(lobby::host_version_blob(legacy, 500, 0)).tag0 == 7);

    const lobby::VersionBlob version_only = chained_blob(hex("04 03 F4 01 00 00"));
    lobby::VersionBlob other{};
    other.fill(0x33);
    other[48] = 0;
    CHECK(lobby::host_version_blob(other, 500, 0) == version_only);

    const Bytes broken_chain = hex("5E E1 7E 69 FF 02 00 7C 04 00");
    lobby::VersionBlob broken{};
    std::ranges::copy(broken_chain, broken.begin());
    CHECK(lobby::host_version_blob(broken, 500, 0) == version_only);
    CHECK(lobby::host_version_blob(chained_blob(hex("04 03 F4 01")), 500, 0) == version_only);
}

TEST_CASE("the legacy short form is its magic and tag 0's value", "[lobby][version]") {
    CHECK(lobby::decode_version_info(hex("6B F8 96 40 07")).tag0 == 7);
    CHECK(lobby::decode_version_info(hex("6B F8 96 40")).tag0 == 0);
}

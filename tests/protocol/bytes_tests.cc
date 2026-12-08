// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/protocol/bytes.hh>

#include <catch2/catch_test_macros.hpp>

#include <array>
#include <cstdint>

using wh::protocol::ByteWriter;

TEST_CASE("a writer says whether more bytes fit", "[bytes]") {
    std::array<std::uint8_t, 6> out{};
    ByteWriter writer(out);
    CHECK(writer.fits(6));
    CHECK_FALSE(writer.fits(7));
    writer.u32(0x04030201);
    CHECK(writer.fits(2));
    CHECK_FALSE(writer.fits(3));
    writer.u16(0x0605);
    CHECK(writer.fits(0));
    CHECK_FALSE(writer.fits(1));
    CHECK(out == std::array<std::uint8_t, 6>{1, 2, 3, 4, 5, 6});
}

// SPDX-License-Identifier: GPL-3.0-or-later
#include <pages/field_text.hh>

#include <catch2/catch_test_macros.hpp>

#include <optional>

using wh::app::field_text;

TEST_CASE("a field's text is what its action carries after the field's name, colons and all", "[app]") {
    CHECK(field_text("host:name:Ola's game: 2", "host:name:") == "Ola's game: 2");
    CHECK(field_text("host:name:", "host:name:") == "");
    CHECK(field_text("host:password:Ola", "host:name:") == std::nullopt);
    CHECK(field_text("host:name", "host:name:") == std::nullopt);
}

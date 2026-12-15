// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/windows/country.hh>

#include <catch2/catch_test_macros.hpp>

#include <string>

TEST_CASE("Windows' user country is empty or two ASCII letters", "[app]") {
    const std::string country = wh::windows::user_country();
    if (!country.empty()) {
        REQUIRE(country.size() == 2);
        const auto is_letter = [](char letter) {
            return (letter >= 'A' && letter <= 'Z') || (letter >= 'a' && letter <= 'z');
        };
        CHECK(is_letter(country[0]));
        CHECK(is_letter(country[1]));
    }

    CHECK(wh::windows::user_country() == country);
}

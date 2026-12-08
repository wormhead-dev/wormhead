// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/utils/utf8.hh>

#include <catch2/catch_test_macros.hpp>

#include <filesystem>

using wh::utils::utf8_path;
using wh::utils::utf8_text;

TEST_CASE("UTF-8 text is a path with the same letters, and back", "[app]") {
    const std::filesystem::path folder(u8"C:/Gry/Robaki \u0142\u00f3d\u017a");

    CHECK(utf8_path("C:/Gry/Robaki \xC5\x82\xC3\xB3\x64\xC5\xBA") == folder);
    CHECK(utf8_text(folder) == "C:/Gry/Robaki \xC5\x82\xC3\xB3\x64\xC5\xBA");
    CHECK(utf8_path(utf8_text(folder)) == folder);
    CHECK(utf8_path("").empty());
    CHECK(utf8_text({}).empty());
}

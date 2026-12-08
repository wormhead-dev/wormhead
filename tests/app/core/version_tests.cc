// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/app/version.hh>

#include <catch2/catch_test_macros.hpp>

#include <regex>
#include <string>

TEST_CASE("the build's version is the one the configure step read, with a commit or none", "[app]") {
    const wh::app::Version version = wh::app::build_version();
    CHECK(version.number == WH_CONFIGURED_VERSION);
    // 12 hex digits, and -modified after them while changes aren't committed.
    CHECK((version.commit.empty() ||
           std::regex_match(std::string(version.commit), std::regex("[0-9a-f]{12}(-modified)?"))));
}

TEST_CASE("a version's text names its commit in brackets, when it has one", "[app]") {
    CHECK(wh::app::version_text({.number = "1.2.3", .commit = "1a2b3c4d5e6f"}) == "1.2.3 (1a2b3c4d5e6f)");
    CHECK(wh::app::version_text({.number = "1.2.3", .commit = "1a2b3c4d5e6f-modified"}) ==
          "1.2.3 (1a2b3c4d5e6f-modified)");
    CHECK(wh::app::version_text({.number = "0.0.0", .commit = ""}) == "0.0.0");
}

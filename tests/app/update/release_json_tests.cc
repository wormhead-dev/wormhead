// SPDX-License-Identifier: GPL-3.0-or-later
#include <release_json.hh>

#include <catch2/catch_test_macros.hpp>

#include <optional>

using wh::update::json_top_level_string;
using wh::update::latest_release_tag;

TEST_CASE("GitHub's latest-release answer names the top-level release tag", "[update]") {
    CHECK(latest_release_tag(R"({"tag_name":"v0.3.0","name":"0.3.0"})") == "0.3.0");
    CHECK(latest_release_tag(R"({ "tag_name" : "v0.3.0" })") == "0.3.0");
    CHECK(latest_release_tag(R"({"name":"x","nested":{"tag_name":"v1.2.3"},"tag_name":"v0.3.0"})") == "0.3.0");
    CHECK(latest_release_tag(R"({"tag\u005fname":"v0.3.0"})") == "0.3.0");
    CHECK(latest_release_tag(R"({"tag_name":"v0.3.0","array":[{"tag_name":"v9.9.9"},null,true,-1.5e2]})") == "0.3.0");
    CHECK(latest_release_tag(R"({"tag_name":"v0.3.0","text":"\u0141"})") == "0.3.0");

    CHECK_FALSE(latest_release_tag(R"({"name":"x"})"));
    CHECK_FALSE(latest_release_tag(R"({"name":"x","nested":{"tag_name":"v1.2.3"}})"));
    CHECK_FALSE(latest_release_tag(R"({"tag_name":"nightly"})"));
    CHECK_FALSE(latest_release_tag(R"({"tag_name":"0.3.0"})"));
    CHECK_FALSE(latest_release_tag(R"({"tag_name":"V0.3.0"})"));
    CHECK_FALSE(latest_release_tag(R"({"tag_name":42})"));
    CHECK_FALSE(latest_release_tag(R"([{"tag_name":"v0.3.0"}])"));
    CHECK_FALSE(latest_release_tag(R"({"tag_name":"v0.3.0"} trailing)"));
    CHECK_FALSE(latest_release_tag(R"({"tag_name":"v0.3.0")"));
    CHECK_FALSE(latest_release_tag(R"({"tag_name":"v0.3.0","x":01})"));
    CHECK_FALSE(latest_release_tag("{"));
}

TEST_CASE("the release JSON parser reads a complete object and nothing else", "[update]") {
    CHECK(json_top_level_string(R"({"tag_name":"v0.3.0"})", "tag_name") == "v0.3.0");
    CHECK(json_top_level_string(R"({"name":"a"})", "tag_name") == std::nullopt);
    CHECK(json_top_level_string(R"({"tag_name":"v0.3"})", "tag_name") == "v0.3");
    CHECK(json_top_level_string(R"({"tag_name":"v0.3.0","bad":"\q"})", "tag_name") == std::nullopt);
    CHECK(json_top_level_string(R"({"tag_name":"v0.3.0","bad":"\u00zz"})", "tag_name") == std::nullopt);
    CHECK(json_top_level_string(R"({"tag_name":"v0.3.0","bad":-})", "tag_name") == std::nullopt);
    CHECK(json_top_level_string(R"({"tag_name":"v0.3.0","x":1.})", "tag_name") == std::nullopt);
    // A duplicate top-level tag_name is ambiguous, even when one is no string.
    CHECK(json_top_level_string(R"({"tag_name":"v0.3.0","tag_name":"v0.4.0"})", "tag_name") == std::nullopt);
    CHECK(json_top_level_string(R"({"tag_name":"v0.3.0","tag_name":null})", "tag_name") == std::nullopt);
    CHECK(json_top_level_string(R"({"tag_name":null,"tag_name":"v0.3.0"})", "tag_name") == std::nullopt);
    CHECK(json_top_level_string(R"({"other":"a","other":"b"})", "tag_name") == std::nullopt);
    // UTF-8 is validated, and escaped surrogate pairs become one code point.
    CHECK(json_top_level_string("{\"tag_name\":\"v0.3.0\",\"text\":\"\xC3\xA9\"}", "tag_name") == "v0.3.0");
    CHECK(json_top_level_string("{\"tag_name\":\"v0.3.0\",\"text\":\"\xC0\xAF\"}", "tag_name") == std::nullopt);
    CHECK(json_top_level_string("{\"tag_name\":\"v0.3.0\",\"text\":\"\xED\xA0\x80\"}", "tag_name") == std::nullopt);
    CHECK(json_top_level_string("{\"tag_name\":\"v0.3.0\",\"text\":\"\xFF\"}", "tag_name") == std::nullopt);
    CHECK(json_top_level_string(R"({"tag_name":"v0.3.0","text":"\uD83D\uDE00"})", "tag_name") == "v0.3.0");
    CHECK(json_top_level_string(R"({"tag_name":"v0.3.0","text":"\uD83D"})", "tag_name") == std::nullopt);
    CHECK(json_top_level_string(R"({"tag_name":"v0.3.0","text":"\uDE00"})", "tag_name") == std::nullopt);
    CHECK(json_top_level_string(R"({"tag_name":"v0.3.0","text":"\uD83D\u0041"})", "tag_name") == std::nullopt);
    CHECK(json_top_level_string(R"({"tag_name":"\uD83D\uDE00"})", "tag_name") == "\xF0\x9F\x98\x80");
    // A byte order mark before the document is passed over.
    CHECK(json_top_level_string("\xEF\xBB\xBF{\"tag_name\":\"v0.3.0\"}", "tag_name") == "v0.3.0");
    CHECK(json_top_level_string("\xEF\xBB\xBF", "tag_name") == std::nullopt);
}

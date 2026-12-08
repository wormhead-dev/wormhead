// SPDX-License-Identifier: GPL-3.0-or-later
#include <vdf.hh>

#include <catch2/catch_test_macros.hpp>

#include <cstddef>
#include <string>
#include <string_view>
#include <vector>

using wh::steam::find_node;
using wh::steam::parse_vdf;
using wh::steam::VDFNode;

namespace {

// As Steam writes libraryfolders.vdf: tabs, CRLF, nested blocks.
constexpr std::string_view LIBRARY_FOLDERS =
    "\"libraryfolders\"\r\n"
    "{\r\n"
    "\t\"0\"\r\n"
    "\t{\r\n"
    "\t\t\"path\"\t\t\"C:\\\\Program Files (x86)\\\\Steam\"\r\n"
    "\t\t\"apps\"\r\n"
    "\t\t{\r\n"
    "\t\t\t\"217200\"\t\t\"512000\"\r\n"
    "\t\t}\r\n"
    "\t}\r\n"
    "}\r\n";

std::vector<VDFNode> parsed(std::string_view text) { return parse_vdf(text).value(); }

bool refused(std::string_view text) { return !parse_vdf(text).has_value(); }

}  // namespace

TEST_CASE("Steam's library list reads as nested nodes", "[app]") {
    const std::vector<VDFNode> nodes = parsed(LIBRARY_FOLDERS);
    REQUIRE(nodes.size() == 1);
    CHECK(nodes[0].key == "libraryfolders");

    const VDFNode* library = find_node(nodes[0].nodes, "0");
    REQUIRE(library != nullptr);
    const VDFNode* path = find_node(library->nodes, "path");
    REQUIRE(path != nullptr);
    CHECK(path->text == "C:\\Program Files (x86)\\Steam");

    const VDFNode* apps = find_node(library->nodes, "apps");
    REQUIRE(apps != nullptr);
    REQUIRE(apps->nodes.size() == 1);
    CHECK(apps->nodes[0].key == "217200");
    CHECK(apps->nodes[0].text == "512000");
}

TEST_CASE("escapes, comments and empty values read as Steam means them", "[app]") {
    const std::vector<VDFNode> nodes = parsed(
        "// a comment\n"
        "\"quoted\" \"say \\\"hi\\\"\\ttab\\nline\" // after a value\n"
        "\"empty\" \"\"\n"
        "\"block\" { }\n"
        "// the end, without a newline");
    REQUIRE(nodes.size() == 3);
    CHECK(nodes[0].text == "say \"hi\"\ttab\nline");
    CHECK(nodes[1].text.empty());
    CHECK(nodes[2].nodes.empty());
}

TEST_CASE("nodes are found in any case, the first of a name first", "[app]") {
    const std::vector<VDFNode> nodes = parsed(
        "\"AppState\" { \"installdir\" \"Worms Armageddon\" }\n"
        "\"appstate\" { }");
    const VDFNode* state = find_node(nodes, "APPSTATE");
    REQUIRE(state != nullptr);
    CHECK(find_node(state->nodes, "InstallDir") != nullptr);
    CHECK(find_node(nodes, "AppStat") == nullptr);
    CHECK(find_node({}, "AppState") == nullptr);
}

TEST_CASE("nothing at all is no nodes", "[app]") {
    CHECK(parsed("").empty());
    CHECK(parsed(" \r\n\t// only a comment").empty());
}

TEST_CASE("broken files are refused with the line they break on", "[app]") {
    CHECK(refused("\"open\" {"));
    CHECK(refused("}"));
    CHECK(refused("\"key\" \"value\" }"));
    CHECK(refused("unquoted \"value\""));
    CHECK(refused("\"key\" unquoted"));
    CHECK(refused("\"key\""));
    CHECK(refused("\"key\" \"never closed"));
    CHECK(refused("\"key\" \"ends in a backslash\\"));
    CHECK(refused("\"key\" \"\\x is no escape\""));

    const auto broken = parse_vdf("\"a\" \"1\"\n\"b\" \"2\"\n\"c\"");
    REQUIRE_FALSE(broken.has_value());
    CHECK(broken.error().starts_with("line 3:"));
}

TEST_CASE("blocks nested past any Steam file are refused", "[app]") {
    constexpr std::size_t DEPTH = 100;
    std::string deep;
    for (std::size_t level = 0; level < DEPTH; ++level) {
        deep += "\"k\" {";
    }

    deep += std::string(DEPTH, '}');
    CHECK(refused(deep));
}

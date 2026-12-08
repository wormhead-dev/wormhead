// SPDX-License-Identifier: GPL-3.0-or-later
// wh::renderer::match_view's players' sidebar: a slot for each player in
// columns, its name in a font for its state, its teams' squares, its frame
// label or lag bar, and the labelled squares past the players.
#include <wh/renderer/match_view/hud/players_sidebar.hh>

#include <catch2/catch_test_macros.hpp>

#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

using wh::renderer::ClipRect;
using wh::renderer::IndexedSurface;
using wh::renderer::match_view::SidebarError;
using wh::renderer::match_view::SidebarPlayer;
using wh::renderer::match_view::SidebarScene;
using wh::renderer::match_view::SidebarTeam;
using wh::renderer::match_view::SidebarText;

namespace {

constexpr std::int32_t BAD_FONT = 99;
constexpr std::int32_t TEXT_HEIGHT = 16;

struct Drawn {
    std::int32_t font = 0;
    std::int32_t x = 0;
    std::int32_t y = 0;
    std::string text;
    ClipRect clip;
    friend bool operator==(const Drawn&, const Drawn&) = default;
};

// Each character a pixel on row y + 1, three apart, inside the clip.
class TestText final : public SidebarText {
public:
    std::optional<Size> draw(std::int32_t font, IndexedSurface& sidebar, std::int32_t x, std::int32_t y,
                             std::string_view text) override {
        if (font == BAD_FONT) {
            return std::nullopt;
        }

        calls.push_back({font, x, y, std::string(text), sidebar.clip()});

        for (std::size_t at = 0; at < text.size(); ++at) {
            sidebar.put_pixel(x + (3 * static_cast<std::int32_t>(at)), y + 1, static_cast<std::uint8_t>(text[at]));
        }

        return Size{.width = 3 * static_cast<std::int32_t>(text.size()), .height = TEXT_HEIGHT};
    }

    std::vector<Drawn> calls;
};

constexpr std::array<std::int32_t, 6> COLOURS{10, 11, 12, 13, 14, 15};

SidebarScene scene() {
    return {.plain_font = 1,
            .alert_font = 2,
            .dropped_font = 3,
            .lagging_font = 4,
            .blank_rows = 1,
            .slots_down = 1,
            .column_width = 60,
            .line_height = 12,
            .lag_limit = 12,
            .backdrop_colour = 5,
            .bar_colour = 6,
            .colours = COLOURS};
}

constexpr std::array<std::int32_t, 1> NO_EXTRA{-1};

}  // namespace

TEST_CASE("each player's slot holds its name and its teams' squares", "[hud][sidebar]") {
    const std::array<SidebarPlayer, 2> players{SidebarPlayer{.name = "Ann"},
                                               SidebarPlayer{.name = "Bo", .waiting = true}};
    const std::array<SidebarTeam, 3> teams{SidebarTeam{.player = 0, .colour = 1}, SidebarTeam{.player = 1, .colour = 3},
                                           SidebarTeam{.player = 0, .colour = 2}};
    auto local = scene();
    local.players = players;
    local.teams = teams;
    local.extra_slots = NO_EXTRA;
    IndexedSurface sidebar(200, 40);
    TestText text;
    REQUIRE(wh::renderer::match_view::draw_players_sidebar(local, sidebar, text));
    CHECK(text.calls ==
          std::vector<Drawn>{{1, 24, 1, "Ann", ClipRect{0, 1, 60, 13}}, {1, 24, 13, "Bo", ClipRect{0, 13, 60, 25}}});
    CHECK(sidebar.at(24, 2) == 'A');
    CHECK(sidebar.at(1, 27) == 5);    // the cleared rows
    CHECK(sidebar.at(1, 28) == 0);
    CHECK(sidebar.at(47, 1) == 5);    // the strip under the two squares
    CHECK(sidebar.at(48, 2) == 11);
    CHECK(sidebar.at(54, 11) == 12);
    CHECK(sidebar.at(54, 12) == 5);
    CHECK(sidebar.at(54, 14) == 13);  // Bo's one square
    CHECK(sidebar.clip() == ClipRect{0, 0, 200, 40});
}

TEST_CASE("in a network game the names show the players' states, with frame labels and lag bars", "[hud][sidebar]") {
    const std::array<SidebarPlayer, 5> players{SidebarPlayer{.name = "Ann",
                                                             .present = true,
                                                             .lag_sent = 150,
                                                             .lag_received = 150,
                                                             .labelled = true,
                                                             .label_alert = true},
                                               SidebarPlayer{.name = "Me", .present = true},
                                               SidebarPlayer{.name = "Cy", .present = true, .lag_sent = 150, .bar = 50},
                                               SidebarPlayer{.name = "Dee", .dropped = true},
                                               SidebarPlayer{.name = "Ed", .labelled = true}};
    constexpr std::array<std::int32_t, 3> EXTRA{20, 3, -1};  // colour 4, then nothing
    auto network = scene();
    network.session = true;
    network.own_player = 1;
    network.players = players;
    network.extra_slots = EXTRA;
    network.slots_down = 2;
    network.blank_rows = -1;  // the cleared rows end at 4
    IndexedSurface sidebar(200, 40);
    TestText text;
    REQUIRE(wh::renderer::match_view::draw_players_sidebar(network, sidebar, text));
    CHECK(text.calls == std::vector<Drawn>{{2, 24, 1, "Ann", ClipRect{0, 1, 60, 13}},
                                           {2, 2, 1, "F1:", ClipRect{0, 1, 60, 13}},
                                           {4, 24, 13, "Cy", ClipRect{0, 13, 60, 25}},
                                           {3, 24, 25, "Dee", ClipRect{0, 25, 60, 37}},
                                           {1, 84, 1, "Ed", ClipRect{60, 1, 120, 13}},
                                           {2, 62, 13, "F9:", ClipRect{60, 13, 120, 25}}});
    CHECK(sidebar.at(53, 1) == 5);    // Ann has no teams: a blank strip
    CHECK(sidebar.at(48, 14) == 6);   // Cy's bar, half of 24
    CHECK(sidebar.at(47, 14) == 0);
    CHECK(sidebar.at(52, 25) == 0);   // Dee is gone: no squares
    CHECK(sidebar.at(79, 18) == 14); // the labelled square past the players
    CHECK(sidebar.at(78, 18) == 0);
    CHECK(sidebar.at(110, 24) == 0);
}

TEST_CASE("a played-back match marks the players it waits on", "[hud][sidebar]") {
    const std::array<SidebarPlayer, 2> players{SidebarPlayer{.name = "Ann", .waiting = true},
                                               SidebarPlayer{.name = "Bo", .waiting = false}};
    auto played = scene();
    played.players = players;
    played.extra_slots = NO_EXTRA;
    played.playback = true;
    played.playback_speed = 5;
    played.blank_rows = -1;
    IndexedSurface first(200, 40);
    TestText fonts_only;
    REQUIRE(wh::renderer::match_view::draw_players_sidebar(played, first, fonts_only));
    CHECK(fonts_only.calls.at(0).font == 2);
    CHECK(fonts_only.calls.at(1).font == 1);
    CHECK(first.at(36, 5) == 0);  // no bar below speed 13

    played.playback_speed = 13;
    played.show_waiting = true;
    IndexedSurface second(200, 40);
    TestText bars;
    REQUIRE(wh::renderer::match_view::draw_players_sidebar(played, second, bars));
    CHECK(second.at(36, 5) == 6);  // a full bar: 24 back from the strip
    CHECK(second.at(35, 5) == 0);
}

TEST_CASE("the sidebar fails as WA.exe would fault", "[hud][sidebar]") {
    const std::array<SidebarPlayer, 1> one{SidebarPlayer{.name = "Ann", .present = true, .labelled = true}};
    constexpr std::array<std::int32_t, 2> EXTRA{30, -1};
    const std::array<SidebarTeam, 1> odd_team{SidebarTeam{.player = 0, .colour = 9}};
    auto broken = scene();
    broken.players = one;
    broken.extra_slots = NO_EXTRA;
    IndexedSurface sidebar(200, 40);
    TestText text;

    auto bad_name = broken;
    bad_name.plain_font = BAD_FONT;
    CHECK(wh::renderer::match_view::draw_players_sidebar(bad_name, sidebar, text) ==
          std::unexpected(SidebarError::TEXT_NO_FONT));

    const std::array<SidebarPlayer, 1> alert{
        SidebarPlayer{.name = "Ann", .present = true, .labelled = true, .label_alert = true}};
    auto bad_label = broken;
    bad_label.players = alert;
    bad_label.session = true;
    bad_label.own_player = -1;
    bad_label.alert_font = BAD_FONT;
    CHECK(wh::renderer::match_view::draw_players_sidebar(bad_label, sidebar, text) ==
          std::unexpected(SidebarError::TEXT_NO_FONT));

    auto bad_square = broken;
    bad_square.teams = odd_team;
    CHECK(wh::renderer::match_view::draw_players_sidebar(bad_square, sidebar, text) ==
          std::unexpected(SidebarError::COLOUR_OUTSIDE));

    auto past_table = broken;
    past_table.session = true;
    past_table.own_player = -1;
    past_table.extra_slots = EXTRA;
    CHECK(wh::renderer::match_view::draw_players_sidebar(past_table, sidebar, text) ==
          std::unexpected(SidebarError::COLOUR_OUTSIDE));
    past_table.alert_font = BAD_FONT;
    past_table.players = {};
    CHECK(wh::renderer::match_view::draw_players_sidebar(past_table, sidebar, text) ==
          std::unexpected(SidebarError::TEXT_NO_FONT));

    auto no_rows = broken;
    no_rows.slots_down = -1;
    CHECK(wh::renderer::match_view::draw_players_sidebar(no_rows, sidebar, text) ==
          std::unexpected(SidebarError::SLOT_DIVIDE_FAULT));
}

TEST_CASE("the slots past the players end at the first negative or the list's end", "[hud][sidebar]") {
    auto empty = scene();
    IndexedSurface sidebar(200, 40);
    TestText text;
    REQUIRE(wh::renderer::match_view::draw_players_sidebar(empty, sidebar, text));
    CHECK(text.calls.empty());
    // Off the picture's edges, a slot's clip is cut to it.
    auto wide = scene();
    wide.column_width = 150;
    wide.line_height = 30;
    const std::array<SidebarPlayer, 2> players{SidebarPlayer{.name = "A"}, SidebarPlayer{.name = "B"}};
    wide.players = players;
    wide.column_width = -10;
    TestText edges;
    REQUIRE(wh::renderer::match_view::draw_players_sidebar(wide, sidebar, edges));
    CHECK(edges.calls.at(0).clip == ClipRect{0, 1, -10, 31});  // only the far edges are cut
    wide.column_width = 150;
    TestText cut;
    REQUIRE(wh::renderer::match_view::draw_players_sidebar(wide, sidebar, cut));
    CHECK(cut.calls.at(1).clip == ClipRect{0, 31, 150, 40});
    wide.slots_down = 0;
    TestText across;
    REQUIRE(wh::renderer::match_view::draw_players_sidebar(wide, sidebar, across));
    CHECK(across.calls.at(1).clip == ClipRect{150, 1, 200, 31});
}

TEST_CASE("the marks a played-back match shows wait on its speed and the scheme", "[hud][sidebar]") {
    const std::array<SidebarPlayer, 2> players{SidebarPlayer{.name = "Ann", .bar = 100, .waiting = true},
                                               SidebarPlayer{.name = "Bo", .bar = 50, .waiting = true}};
    constexpr std::array<std::int32_t, 2> EXTRA{20, -1};
    auto played = scene();
    played.players = players;
    played.extra_slots = EXTRA;  // past the players, only a network game labels a slot
    played.playback = true;
    played.playback_speed = 4;
    TestText slow;
    IndexedSurface sidebar(200, 40);
    REQUIRE(wh::renderer::match_view::draw_players_sidebar(played, sidebar, slow));
    CHECK(slow.calls.size() == 2);
    CHECK(slow.calls.at(0).font == 1);

    played.playback_speed = 13;
    TestText unasked;
    REQUIRE(wh::renderer::match_view::draw_players_sidebar(played, sidebar, unasked));
    CHECK(unasked.calls.at(0).font == 2);

    played.playback_speed = 12;
    played.show_waiting = true;
    played.blank_rows = -1;
    IndexedSurface early(200, 40);
    TestText under;
    REQUIRE(wh::renderer::match_view::draw_players_sidebar(played, early, under));
    CHECK(early.at(48, 15) == 0);  // no bars below speed 13

    played.playback_speed = 13;
    IndexedSurface full(200, 40);
    TestText none;
    REQUIRE(wh::renderer::match_view::draw_players_sidebar(played, full, none));
    CHECK(full.at(35, 5) == 0);  // Ann's whole share gone: no bar
    CHECK(full.at(48, 15) == 6);
}

TEST_CASE("rows above the picture are cut to its top", "[hud][sidebar]") {
    const std::array<SidebarPlayer, 2> players{SidebarPlayer{.name = "A"}, SidebarPlayer{.name = "B"}};
    auto upward = scene();
    upward.players = players;
    upward.line_height = -20;
    IndexedSurface sidebar(200, 40);
    TestText text;
    REQUIRE(wh::renderer::match_view::draw_players_sidebar(upward, sidebar, text));
    CHECK(text.calls.at(1).clip == ClipRect{0, 0, 60, -39});
}

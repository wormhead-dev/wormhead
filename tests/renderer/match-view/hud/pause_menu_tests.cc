// SPDX-License-Identifier: GPL-3.0-or-later
// wh::renderer::match_view::PauseMenu: the Escape menu's pictures, its presses
// (the menu's and the confirmation's), its slides and its draws
#include <wh/renderer/match_view/hud/pause_menu.hh>

#include <support/menu_font.hh>

#include <catch2/catch_test_macros.hpp>

#include <array>
#include <cstdint>
#include <memory>
#include <string_view>
#include <variant>
#include <vector>

using wh::renderer::match_view::MenuChoice;
using wh::renderer::match_view::MenuOpen;
using wh::renderer::match_view::MenuPress;
using wh::renderer::match_view::PauseMenu;
using wh::renderer::match_view::PauseMenuTeam;
using namespace wh::renderer::match_view::testing;

namespace {

constexpr wh::renderer::match_view::PauseMenuColours COLOURS{
    .backdrop = 7, .lines = 8, .confirm_lines = 6, .pointed = 9};
constexpr std::int32_t START_VOLUME = 0x8000;

struct Fonts {
    wh::assets::Font face = menu_font();
    std::array<const wh::assets::Font*, 31> table{};
    wh::renderer::match_view::FontTextDriver driver{table};

    Fonts() { table.fill(&face); }
};

wh::renderer::match_view::PauseMenuWords words() {
    return {.rounds_to_win = "R",
            .minimise = "M",
            .volume = "V",
            .sudden_death = "S",
            .draw = "D",
            .quit = "Q",
            .confirm = "C",
            .yes = "Y",
            .no = "N"};
}

MenuPress taken(MenuPress::Kind kind, MenuChoice choice = MenuChoice::SUDDEN_DEATH) {
    return {.kind = kind, .choice = choice, .consume = true, .sound = wh::renderer::match_view::MENU_TAKEN_SOUND};
}

MenuPress refused() {
    return {.kind = MenuPress::Kind::REFUSED, .consume = true, .sound = wh::renderer::match_view::MENU_REFUSED_SOUND};
}

std::vector<std::int32_t> choices(const wh::renderer::match_view::MenuView& view) {
    std::vector<std::int32_t> made;

    for (const auto& item : view.items()) {
        made.push_back(item.choice);
    }

    return made;
}

// The menu without the wins, with every choice offered: Minimise at row 4,
// then Sudden Death, Draw, Quit and the slider 11 apart, 63 rows shown.
PauseMenu every_choice(Fonts& fonts) {
    PauseMenu menu(COLOURS, START_VOLUME);
    menu.open({.wins_shown = false, .sudden_death = true, .draw = true}, words(), fonts.driver);
    return menu;
}

// Moves the menu's pointer to (x, y) without a press.
void point_menu(PauseMenu& menu, Fonts& fonts, std::int32_t x, std::int32_t y) {
    static_cast<void>(menu.press_menu(x - menu.menu_view().pointer_x(), y - menu.menu_view().pointer_y(), false,
                                      words(), fonts.driver));
}

}  // namespace

TEST_CASE("the menu's teams are the roster's active ones with their living worms' health", "[pause-menu]") {
    const auto match = std::make_unique<wh::sim::MatchState>();
    const auto settings = std::make_unique<wh::sim::SettingsBlock>();
    CHECK(wh::renderer::match_view::pause_menu_teams(*match, *settings).empty());
    settings->team_count = 3;
    match->data.teams.team_count = 3;
    settings->roster[0].name = {'A', 'B'};
    settings->roster[0].speech_bank = 2;
    settings->roster[0].wins = 1;
    settings->roster[1].passive = 1;
    settings->roster[2].name.fill('x');
    match->data.teams.teams[0].worm_count = 2;
    match->data.teams.teams[0].worms[0].health = 40;
    match->data.teams.teams[0].worms[1].health = 60;
    match->data.teams.teams[0].worms[2].health = 999;  // past its worms
    match->data.teams.teams[2].worm_count = 1;
    match->data.teams.teams[2].worms[0].health = 70;
    match->data.teams.teams[2].eliminated = 1;
    const std::vector<PauseMenuTeam> teams = wh::renderer::match_view::pause_menu_teams(*match, *settings);
    REQUIRE(teams.size() == 2);
    CHECK(teams[0].name == "AB");
    CHECK(teams[0].colour == 2);
    CHECK(teams[0].wins == 1);
    CHECK(teams[0].health == 100);
    CHECK(teams[1].name == std::string(17, 'x'));
    CHECK(teams[1].health == 0);
}

TEST_CASE("the menu's volume starts at the settings' percentage", "[pause-menu]") {
    CHECK(wh::renderer::match_view::menu_volume(100) == 0x10000);
    CHECK(wh::renderer::match_view::menu_volume(50) == 0x8000);
    CHECK(wh::renderer::match_view::menu_volume(33) == (33 << 16) / 100);
}

TEST_CASE("a front end's own menu sets the volume heard at once, held to 0..1.0", "[pause-menu]") {
    wh::renderer::match_view::PauseMenu menu({}, wh::renderer::match_view::menu_volume(70));
    menu.set_volume(0x4000);
    CHECK(menu.volume() == 0x4000);
    CHECK(menu.heard_volume() == 0x4000);
    menu.set_volume(-1);
    CHECK(menu.volume() == 0);
    CHECK(menu.heard_volume() == 0);
    menu.set_volume(0x10001);
    CHECK(menu.volume() == 0x10000);
    CHECK(menu.heard_volume() == 0x10000);
}

TEST_CASE("the menu lists the rounds to win, the teams by rank, then its choices", "[pause-menu]") {
    Fonts fonts;
    PauseMenu menu(COLOURS, START_VOLUME);
    const std::array<PauseMenuTeam, 3> teams{PauseMenuTeam{.name = "AA", .colour = 1, .wins = 0, .health = 100},
                                             PauseMenuTeam{.name = "BBBB", .colour = 2, .wins = 1, .health = 5},
                                             PauseMenuTeam{.name = "C", .colour = 0, .wins = 0, .health = 300}};
    menu.open({.wins_shown = true, .teams = teams, .sudden_death = true, .draw = true}, words(), fonts.driver);
    const auto& picture = menu.menu_picture();
    // The title, its lines at rows 13 and 14; the teams from row 15, most
    // first, each name 16 pixels left of the middle.
    CHECK(picture.at((340 - 4) / 2, 3) != COLOURS.backdrop);
    CHECK(picture.at(100, 13) == COLOURS.lines);
    CHECK(picture.at(100, 14) == COLOURS.lines);
    CHECK(picture.at((340 - 16) / 2 - 16, 16) != COLOURS.backdrop);
    CHECK(picture.at((340 - 16) / 2 - 16, 27) == COLOURS.backdrop);
    CHECK(picture.at((340 - 4) / 2 - 16, 27) != COLOURS.backdrop);
    CHECK(picture.at((340 - 8) / 2 - 16, 38) != COLOURS.backdrop);
    CHECK(picture.at(340 - 2 - 20, 16) != COLOURS.backdrop);
    CHECK(picture.at(100, 48) == COLOURS.lines);
    CHECK(picture.at(100, 49) == COLOURS.lines);
    // The choices from row 52, the border two pixels thick, its corners
    // cleared.
    const wh::renderer::match_view::MenuView& view = menu.menu_view();
    CHECK(choices(view) == std::vector<std::int32_t>{3, 0, 1, 2, 4});
    CHECK(view.items().at(0).text_y == 52);
    CHECK(view.items().at(4).text_y == 96);
    CHECK(view.items().at(4).slider);
    CHECK(view.items().at(4).slider_colour == COLOURS.lines);
    CHECK(view.width() == 340);
    CHECK(view.height() == 111);
    CHECK(picture.at(0, 0) == 0);
    CHECK(picture.at(339, 0) == 0);
    CHECK(picture.at(0, 110) == 0);
    CHECK(picture.at(339, 110) == 0);
    CHECK(picture.at(1, 0) == COLOURS.lines);
    CHECK(picture.at(0, 1) == COLOURS.lines);
    CHECK(picture.at(1, 109) == COLOURS.lines);
    CHECK(picture.at(338, 50) == COLOURS.lines);
    CHECK(picture.at(337, 50) == COLOURS.backdrop);
}

TEST_CASE("without the wins or the match's offers the menu is three choices", "[pause-menu]") {
    Fonts fonts;
    PauseMenu menu(COLOURS, START_VOLUME);
    menu.open({.wins_shown = false}, words(), fonts.driver);
    const wh::renderer::match_view::MenuView& view = menu.menu_view();
    CHECK(choices(view) == std::vector<std::int32_t>{3, 2, 4});
    CHECK(view.items().at(0).text_y == 4);
    CHECK(view.height() == 41);
    // The pointer stays where it was, within the part shown.
    CHECK(view.pointer_x() == 170);
    CHECK(view.pointer_y() == 41);
    CHECK_FALSE(view.pointer_shown());
}

TEST_CASE("a press on the menu refuses, moves the volume, minimises or asks to confirm", "[pause-menu]") {
    Fonts fonts;
    PauseMenu menu(COLOURS, START_VOLUME);
    menu.open({.wins_shown = false}, words(), fonts.driver);
    CHECK(menu.volume() == START_VOLUME);
    CHECK(menu.heard_volume() == 0);
    // Up, or over nothing.
    CHECK(menu.press_menu(0, 0, false, words(), fonts.driver) == MenuPress{});
    CHECK(menu.press_menu(0, 0, true, words(), fonts.driver) == refused());
    // The slider: the volume heard follows it once.
    point_menu(menu, fonts, 100, 30);
    CHECK(menu.press_menu(0, 0, true, words(), fonts.driver) ==
          MenuPress{.kind = MenuPress::Kind::VOLUME, .sound = wh::renderer::match_view::MENU_TAKEN_SOUND});
    CHECK(menu.volume() == ((100 - 11 - 3) << 16) / (335 - 11 - 5));
    CHECK(menu.heard_volume() == menu.volume());
    CHECK(menu.press_menu(0, 0, true, words(), fonts.driver) == MenuPress{});
    menu.hear_volume();
    // Minimise, then Quit, which opens the confirmation with its pointer on
    // "Yes".
    point_menu(menu, fonts, 170, 10);
    CHECK(menu.press_menu(0, 0, true, words(), fonts.driver) ==
          MenuPress{.kind = MenuPress::Kind::MINIMISE, .choice = MenuChoice::MINIMISE, .consume = true});
    point_menu(menu, fonts, 170, 20);
    CHECK(menu.press_menu(0, 0, true, words(), fonts.driver) == taken(MenuPress::Kind::ASKED, MenuChoice::QUIT));
    const wh::renderer::match_view::MenuView& confirmation = menu.confirmation_view();
    CHECK(choices(confirmation) == std::vector<std::int32_t>{0, 1});
    CHECK(confirmation.items().at(0).text_y == 17);
    CHECK(confirmation.pointer_shown());
    CHECK(confirmation.pointer_x() == 63);
    CHECK(confirmation.pointer_y() == 22);
    CHECK(confirmation.height() == 32);
    const auto& picture = menu.confirmation_picture();
    CHECK(picture.at(100, 13) == COLOURS.confirm_lines);
    CHECK(picture.at(100, 14) == COLOURS.confirm_lines);
    CHECK(picture.at(0, 31) == 0);
    CHECK(picture.at(1, 31) == COLOURS.confirm_lines);
}

TEST_CASE("the confirmation answers no, or yes to the choice the menu's pointer rests on", "[pause-menu]") {
    Fonts fonts;
    PauseMenu menu = every_choice(fonts);
    point_menu(menu, fonts, 170, 40);  // Quit
    REQUIRE(menu.press_menu(0, 0, true, words(), fonts.driver).kind == MenuPress::Kind::ASKED);
    // Up still consumes the buttons; over nothing is refused.
    CHECK(menu.press_confirmation(0, 0, false) == MenuPress{.consume = true});
    CHECK(menu.press_confirmation(0, 30, true) == refused());
    CHECK(menu.press_confirmation(127 - 63, 22 - 32, true) == taken(MenuPress::Kind::BACK));
    CHECK(menu.press_confirmation(63 - 127, 0, true) == taken(MenuPress::Kind::CHOSEN, MenuChoice::QUIT));
    point_menu(menu, fonts, 170, 6);  // Minimise is never confirmed
    CHECK(menu.press_confirmation(0, 0, true) ==
          MenuPress{.consume = true, .sound = wh::renderer::match_view::MENU_TAKEN_SOUND});
    point_menu(menu, fonts, 0, 200);  // nothing
    CHECK(menu.press_confirmation(0, 0, true) ==
          MenuPress{.consume = true, .sound = wh::renderer::match_view::MENU_TAKEN_SOUND});
    point_menu(menu, fonts, 170, 17);
    CHECK(menu.press_confirmation(0, 0, true) == taken(MenuPress::Kind::CHOSEN, MenuChoice::SUDDEN_DEATH));
    point_menu(menu, fonts, 170, 28);
    CHECK(menu.press_confirmation(0, 0, true) == taken(MenuPress::Kind::CHOSEN, MenuChoice::DRAW));
    // The slider under the menu's pointer leaves "Yes" as the choice.
    point_menu(menu, fonts, 200, 52);
    CHECK(menu.press_confirmation(0, 0, true) == taken(MenuPress::Kind::CHOSEN, MenuChoice::SUDDEN_DEATH));
}

TEST_CASE("the menu slides in while open and the confirmation while it asks", "[pause-menu]") {
    Fonts fonts;
    PauseMenu menu = every_choice(fonts);
    const wh::renderer::match_view::EngineSlew slew{.least = 0x2000, .decay = 0};
    menu.slide(MenuOpen::MENU, 0x1000, slew, false);
    CHECK(menu.menu_slide() == 0x1000);
    CHECK(menu.confirmation_slide() == 0);
    menu.slide(MenuOpen::CONFIRMATION, 0x1000, slew, false);
    CHECK(menu.menu_slide() == 0x2000);
    CHECK(menu.confirmation_slide() == 0x2000);
    menu.slide(MenuOpen::NONE, 0, {}, true);
    CHECK(menu.menu_slide() == 0);
    CHECK(menu.confirmation_slide() == 0);
}

TEST_CASE("the menus are drawn where they have slid to, with the pointer over the open one", "[pause-menu]") {
    Fonts fonts;
    PauseMenu menu(COLOURS, START_VOLUME);
    const auto menu_image = static_cast<wh::renderer::ImageId>(11);
    const auto confirmation_image = static_cast<wh::renderer::ImageId>(12);
    CHECK(menu.draw(MenuOpen::NONE, 640, fonts.driver, menu_image, confirmation_image).empty());
    menu.open({.wins_shown = false}, words(), fonts.driver);
    point_menu(menu, fonts, 170, 20);
    REQUIRE(menu.press_menu(0, 0, true, words(), fonts.driver).kind == MenuPress::Kind::ASKED);
    menu.slide(MenuOpen::CONFIRMATION, 0, {}, true);
    const std::int32_t x = (170 - 320 + 8) << 16;
    const std::int32_t y = ((9 << 16) / 2) + (0x10000 * 40) - 0x400000;
    using wh::math::Fixed;
    using wh::renderer::driver::DrawImage;
    using wh::renderer::driver::DrawSprite;
    const auto calls = menu.draw(MenuOpen::CONFIRMATION, 640, fonts.driver, menu_image, confirmation_image);
    REQUIRE(calls.size() == 3);
    CHECK(std::get<DrawImage>(calls[0]) == DrawImage{.x = Fixed::from_raw(x),
                                                     .y = Fixed::from_raw(y),
                                                     .image = confirmation_image,
                                                     .source_left = 0,
                                                     .source_top = 0,
                                                     .source_right = 192,
                                                     .source_bottom = 32,
                                                     .blit_flags = 0x100000});
    CHECK(std::get<DrawSprite>(calls[1]) == DrawSprite{.x = Fixed::from_raw(x + ((63 - 96 + 10) << 16)),
                                                       .y = Fixed::from_raw(y + ((22 - 16 + 10) << 16)),
                                                       .sprite = 32,
                                                       .phase = 40960});
    CHECK(std::get<DrawImage>(calls[2]) == DrawImage{.x = Fixed::from_raw(x),
                                                     .y = Fixed::from_raw(-0x400000),
                                                     .image = menu_image,
                                                     .source_left = 0,
                                                     .source_top = 0,
                                                     .source_right = 340,
                                                     .source_bottom = 41,
                                                     .blit_flags = 0x100000});
    // The menu open, half in: the confirmation out of sight.
    menu.slide(MenuOpen::NONE, 0, {}, true);
    menu.slide(MenuOpen::MENU, 0x8000, {}, false);
    const auto open = menu.draw(MenuOpen::MENU, 640, fonts.driver, menu_image, confirmation_image);
    REQUIRE(open.size() == 2);
    const std::int32_t half = x - (0x8000 * 348);
    CHECK(std::get<DrawImage>(open[0]).x == Fixed::from_raw(half));
    CHECK(std::get<DrawSprite>(open[1]) == DrawSprite{.x = Fixed::from_raw(half + ((170 - 170 + 10) << 16)),
                                                      .y = Fixed::from_raw((20 - 20 - 54) * 0x10000),
                                                      .sprite = 32,
                                                      .phase = 40960});
}

TEST_CASE("a font the driver lacks leaves the last sizes standing", "[pause-menu]") {
    Fonts fonts;
    PauseMenu menu(COLOURS, START_VOLUME);
    // A team in font 40, which no driver has: its rows go down by the
    // title's height, and its text is not drawn.
    const std::array<PauseMenuTeam, 1> teams{PauseMenuTeam{.name = "AA", .colour = 31, .wins = 0, .health = 0}};
    menu.open({.wins_shown = true, .teams = teams}, words(), fonts.driver);
    CHECK(menu.menu_view().items().at(0).text_y == 15 + 11 + 2 + 2);
    CHECK(menu.menu_picture().at((340 - 8) / 2 - 16, 16) == COLOURS.backdrop);
    // No fonts at all: no sizes, and no choices.
    const std::array<const wh::assets::Font*, 1> none{};
    wh::renderer::match_view::FontTextDriver empty(none);
    menu.open({.wins_shown = false}, words(), empty);
    CHECK(menu.menu_view().items().empty());
    CHECK(menu.menu_view().height() == 11);
}

TEST_CASE("the confirmation shows without the pointer while the menu takes it", "[pause-menu]") {
    Fonts fonts;
    PauseMenu menu = every_choice(fonts);
    point_menu(menu, fonts, 170, 40);
    REQUIRE(menu.press_menu(0, 0, true, words(), fonts.driver).kind == MenuPress::Kind::ASKED);
    menu.slide(MenuOpen::CONFIRMATION, 0, {}, true);
    const auto calls = menu.draw(MenuOpen::MENU, 640, fonts.driver, static_cast<wh::renderer::ImageId>(1),
                                 static_cast<wh::renderer::ImageId>(2));
    REQUIRE(calls.size() == 3);
    CHECK(std::holds_alternative<wh::renderer::driver::DrawImage>(calls[0]));
    CHECK(std::holds_alternative<wh::renderer::driver::DrawImage>(calls[1]));
    CHECK(std::holds_alternative<wh::renderer::driver::DrawSprite>(calls[2]));
}

TEST_CASE("the menu's words are the language's, the title with the rounds to win", "[pause-menu]") {
    constexpr std::string_view FILE_TEXT =
        "\xEF\xBB\xBF"
        "English\n"
        "GAME_ROUNDS_TO_WIN \"\\1 to win\"\n"
        "GAME_MINIMISE_GAME \"Minimise\"\n"
        "GAME_NO \"No\"\n";
    std::vector<std::uint8_t> bytes;

    for (const char character : FILE_TEXT) {
        bytes.push_back(static_cast<std::uint8_t>(character));
    }

    const wh::assets::LanguageTable table(wh::assets::read_language_file(bytes).value());
    const wh::renderer::match_view::PauseMenuWords made =
        wh::renderer::match_view::pause_menu_words({.english = &table, .logic_version = 500}, 2);
    CHECK(made.rounds_to_win == "2 to win");
    CHECK(made.minimise == "Minimise");
    CHECK(made.no == "No");
}

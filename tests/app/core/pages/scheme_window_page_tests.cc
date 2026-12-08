// SPDX-License-Identifier: GPL-3.0-or-later
#include <pages/scheme_window.hh>
#include <pages/scheme_window_page.hh>

#include <wh/assets/game_files/scheme.hh>
#include <wh/game/schemes/match_scheme.hh>
#include <wh/game/schemes/user_schemes.hh>
#include <wh/rmlui/page_values.hh>

#include <support/builtin_schemes_program.hh>

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <optional>
#include <string>
#include <string_view>
#include <utility>

using wh::app::name_refusal;
using wh::app::scheme_file_values;
using wh::app::scheme_window_action;
using wh::app::scheme_window_values;
using wh::app::SchemeWindow;
using wh::app::SchemeWindowAction;
using wh::app::SchemeWindowAsk;
using wh::game::MatchScheme;
using wh::game::SchemeNameError;
using wh::rmlui::PageValue;

namespace {

PageValue text(std::string_view value) { return PageValue{std::string(value)}; }

SchemeWindow saving(std::string name) {
    return SchemeWindow{
        .kind = SchemeWindow::Kind::SAVE, .name = std::move(name), .asks_over = false, .refused = std::nullopt};
}

}  // namespace

TEST_CASE("the scheme window's controls ask for what their actions name", "[app]") {
    const auto [action, asked] = GENERATE(table<std::string_view, std::optional<SchemeWindowAction>>({
        {"scheme:save-as", SchemeWindowAction{.ask = SchemeWindowAsk::SAVE_AS, .typed = std::nullopt}},
        {"scheme:delete", SchemeWindowAction{.ask = SchemeWindowAsk::DELETE, .typed = std::nullopt}},
        {"scheme:delete-file", SchemeWindowAction{.ask = SchemeWindowAsk::DELETE_FILE, .typed = std::nullopt}},
        {"scheme:cancel", SchemeWindowAction{.ask = SchemeWindowAsk::CANCEL, .typed = std::nullopt}},
        {"scheme:save", SchemeWindowAction{.ask = SchemeWindowAsk::SAVE, .typed = std::nullopt}},
        {"scheme:save:My: rules", SchemeWindowAction{.ask = SchemeWindowAsk::SAVE, .typed = "My: rules"}},
        {"scheme:name:My rules", SchemeWindowAction{.ask = SchemeWindowAsk::NAME, .typed = "My rules"}},
        {"scheme:name:", SchemeWindowAction{.ask = SchemeWindowAsk::NAME, .typed = ""}},
        {"scheme:pick:up", std::nullopt},
        {"scheme:deleted", std::nullopt},
        {"match:start", std::nullopt},
    }));
    CAPTURE(action);
    CHECK(scheme_window_action(action) == asked);
}

TEST_CASE("with no scheme window the page shows none", "[app]") {
    const auto values = scheme_window_values(std::nullopt);
    CHECK(values.at("scheme_window") == text(""));
    CHECK(values.at("save_name") == text(""));
    CHECK(values.at("save_note") == text(""));
    CHECK(values.at("save_refused") == PageValue{false});
    CHECK(values.at("save_button") == text("SAVE"));
    CHECK(values.at("save_hint") == text("Save"));
}

TEST_CASE("the window to save shows the name typed and where it goes", "[app]") {
    const auto values = scheme_window_values(saving("My rules"));
    CHECK(values.at("scheme_window") == text("save"));
    CHECK(values.at("save_name") == text("My rules"));
    CHECK(values.at("save_note") == text("It goes in the game's Schemes folder, where Worms Armageddon finds it too."));
    CHECK(values.at("save_refused") == PageValue{false});
    CHECK(values.at("save_button") == text("SAVE"));
    CHECK(values.at("save_hint") == text("Save"));
}

TEST_CASE("the window to save asks before it saves over a name saved already", "[app]") {
    SchemeWindow window = saving("My rules");
    window.asks_over = true;
    const auto values = scheme_window_values(window);
    CHECK(values.at("save_note") == text("My rules is saved already. Save over it?"));
    CHECK(values.at("save_refused") == PageValue{true});
    CHECK(values.at("save_button") == text("SAVE OVER IT"));
    CHECK(values.at("save_hint") == text("Save over it"));
}

TEST_CASE("the window to save says why a name can't be a scheme's", "[app]") {
    SchemeWindow window = saving("CON");
    window.refused = SchemeNameError::DEVICE;
    const auto values = scheme_window_values(window);
    CHECK(values.at("save_note") == text("Windows keeps that name for a device: choose another."));
    CHECK(values.at("save_refused") == PageValue{true});
    CHECK(values.at("save_button") == text("SAVE"));
}

TEST_CASE("each reason a name is refused has its own line", "[app]") {
    const auto [error, line] = GENERATE(table<SchemeNameError, std::string_view>({
        {SchemeNameError::EMPTY, "Type a name first."},
        {SchemeNameError::TOO_LONG, "A name takes 32 characters at most."},
        {SchemeNameError::CHARACTER, "A name can't hold \\ / : * ? \" < > |."},
        {SchemeNameError::CODE_PAGE, "This name has a letter the game can't use on this computer."},
        {SchemeNameError::DEVICE, "Windows keeps that name for a device: choose another."},
        {SchemeNameError::BUILTIN, "Names from {{01}} to {{13}} are the game's own schemes."},
    }));
    CHECK(name_refusal(error) == line);
}

TEST_CASE("the window to delete shows none of the save's lines", "[app]") {
    const auto values = scheme_window_values(
        SchemeWindow{.kind = SchemeWindow::Kind::DELETE, .name = "", .asks_over = false, .refused = std::nullopt});
    CHECK(values.at("scheme_window") == text("delete"));
    CHECK(values.at("save_name") == text(""));
    CHECK(values.at("save_note") == text(""));
}

TEST_CASE("DELETE is on for one of the player's files alone, named by it", "[app]") {
    const auto builtin = scheme_file_values(MatchScheme(wh::assets::test::made_builtin_schemes()));
    CHECK(builtin.at("can_delete") == PageValue{false});
    CHECK(builtin.at("delete_name") == text(""));

    const auto bytes = wh::assets::test::made_builtin_schemes().load(3).bytes;
    const auto file = scheme_file_values(MatchScheme::from_file("My rules", bytes));
    CHECK(file.at("can_delete") == PageValue{true});
    CHECK(file.at("delete_name") == text("My rules"));
}

// SPDX-License-Identifier: GPL-3.0-or-later
#include <controls/control_asked.hh>
#include <controls/control_rows.hh>
#include <pages/controls_page.hh>

#include <wh/controls/actions/binding_set.hh>
#include <wh/controls/profile/default_bindings.hh>
#include <wh/rmlui/page_values.hh>

#include <catch2/catch_test_macros.hpp>

#include <cstddef>
#include <format>
#include <optional>
#include <string>
#include <variant>

using wh::app::control_asked;
using wh::app::control_rows;
using wh::app::ControlAsked;
using wh::app::ControlDevice;
using wh::app::controls_reset_pressed;
using wh::app::controls_values;
using wh::rmlui::PageField;
using wh::rmlui::PageFields;
using wh::rmlui::PageRows;
using wh::rmlui::PageValue;

namespace {

const PageRows& rows_of(const wh::rmlui::PageValues& values, const char* name) {
    return std::get<PageRows>(values.at(name));
}

std::string text(const PageField& field) { return std::get<std::string>(field); }

constexpr std::size_t FIRE = 6;
constexpr std::size_t MOVE_VIEW = 18;
constexpr std::size_t DETAIL_LEVEL = 25;

}  // namespace

TEST_CASE("the Controls section lists the match's rows, then the open weapon panel's, the screen's and a replay's",
          "[app]") {
    const auto values = controls_values(wh::controls::default_bindings(), std::nullopt);
    const PageRows& match = rows_of(values, "match_controls");
    const PageRows& panel = rows_of(values, "panel_controls");
    const PageRows& screen = rows_of(values, "screen_controls");
    const PageRows& replay = rows_of(values, "replay_controls");
    const PageRows& chat = rows_of(values, "chat_controls");
    REQUIRE(match.size() + panel.size() + screen.size() + replay.size() + chat.size() == control_rows().size());
    REQUIRE(text(match.at(FIRE).at("name")) == "Fire");
    CHECK(text(match.at(FIRE).at("keys")) == "Space");
    CHECK(text(match.at(FIRE).at("pad")) == "A");
    CHECK(text(match.at(FIRE).at("keys_action")) == "settings:controls:6:keys");
    CHECK(text(match.at(FIRE).at("pad_action")) == "settings:controls:6:pad");
    CHECK(match.at(FIRE).at("keys_asked") == PageField{false});
    CHECK(values.at("controls_asked") == PageValue{false});
    CHECK(values.at("asked_name") == PageValue{std::string()});

    const PageFields& panel_left = panel.front();
    CHECK(text(panel_left.at("name")) == "Weapon panel left");
    CHECK(text(panel_left.at("keys")) == "None");
    CHECK(text(panel_left.at("keys_action")) == std::format("settings:controls:{}:keys", match.size()));
    CHECK(text(panel_left.at("pad_action")) == std::format("settings:controls:{}:pad", match.size()));

    const PageFields& bars = screen.at(3);
    CHECK(text(bars.at("name")) == "Energy bars");
    CHECK(text(bars.at("keys")) == "Shift+Delete");
    CHECK(text(bars.at("pad")) == "None");
    CHECK(text(bars.at("keys_action")) ==
          std::format("settings:controls:{}:keys", match.size() + panel.size() + std::size_t{3}));

    const PageFields& two = replay.at(2);
    CHECK(text(two.at("name")) == "Speed 2x");
    CHECK(text(two.at("keys")) == "3");
    CHECK(text(two.at("pad")) == "None");
    CHECK(text(two.at("keys_action")) ==
          std::format("settings:controls:{}:keys", match.size() + panel.size() + screen.size() + std::size_t{2}));
    CHECK(text(replay.back().at("name")) == "Mark the frame");
    CHECK(text(replay.back().at("keys")) == "M");
    CHECK(text(chat.front().at("name")) == "Open the chat line");
    CHECK(text(chat.at(2).at("keys")) == "Ctrl+Page Down");
    CHECK(text(chat.back().at("keys_action")) ==
          std::format("settings:controls:{}:keys", control_rows().size() - std::size_t{1}));

    // What can't be changed has no action, and shows what does it.
    const PageFields& view = match.at(MOVE_VIEW);
    REQUIRE(text(view.at("name")) == "Move the view");
    CHECK(text(view.at("keys")) == "Mouse");
    CHECK(text(view.at("keys_action")).empty());
    CHECK(text(view.at("pad")) == "Right stick");
}

TEST_CASE("the Controls section's column asked says what to press, the others as they are", "[app]") {
    const auto asked = ControlAsked{.row = FIRE, .device = ControlDevice::GAMEPAD};
    const auto values = controls_values(wh::controls::default_bindings(), asked);
    const PageRows& match = rows_of(values, "match_controls");
    CHECK(text(match.at(FIRE).at("pad")) == "Press a button");
    CHECK(match.at(FIRE).at("pad_asked") == PageField{true});
    CHECK(text(match.at(FIRE).at("keys")) == "Space");
    CHECK(match.at(FIRE).at("keys_asked") == PageField{false});
    CHECK(text(match.at(0).at("pad")) != "Press a button");
    CHECK(values.at("controls_asked") == PageValue{true});
    CHECK(values.at("asked_pad") == PageValue{true});
    CHECK(values.at("asked_stick") == PageValue{false});
    CHECK(values.at("asked_name") == PageValue{std::string("Fire")});

    const auto keys =
        controls_values(wh::controls::default_bindings(), ControlAsked{.row = FIRE, .device = ControlDevice::KEYBOARD});
    CHECK(text(rows_of(keys, "match_controls").at(FIRE).at("keys")) == "Press a key");
    CHECK(keys.at("asked_pad") == PageValue{false});

    const auto stick = controls_values(wh::controls::default_bindings(),
                                       ControlAsked{.row = MOVE_VIEW, .device = ControlDevice::GAMEPAD});
    CHECK(text(rows_of(stick, "match_controls").at(MOVE_VIEW).at("pad")) == "Push a stick");
    CHECK(stick.at("asked_stick") == PageValue{true});
    CHECK(stick.at("asked_held") == PageValue{false});

    const auto screen = controls_values(wh::controls::default_bindings(),
                                        ControlAsked{.row = DETAIL_LEVEL, .device = ControlDevice::KEYBOARD});
    CHECK(text(rows_of(screen, "screen_controls").front().at("keys")) == "Press a key");
    CHECK(screen.at("asked_held") == PageValue{true});
    CHECK(screen.at("asked_name") == PageValue{std::string("Detail level")});

    const std::size_t fewer_lines = control_rows().size() - std::size_t{1};
    const auto chat = controls_values(wh::controls::default_bindings(),
                                      ControlAsked{.row = fewer_lines, .device = ControlDevice::KEYBOARD});
    CHECK(text(rows_of(chat, "chat_controls").back().at("keys")) == "Press a key");
    CHECK(chat.at("asked_held") == PageValue{true});
}

TEST_CASE("a Controls row's action names its row and column, a column that can be changed only", "[app]") {
    CHECK(control_asked("settings:controls:6:keys") == ControlAsked{.row = FIRE, .device = ControlDevice::KEYBOARD});
    CHECK(control_asked("settings:controls:6:pad") == ControlAsked{.row = FIRE, .device = ControlDevice::GAMEPAD});
    CHECK(control_asked("settings:controls:0:pad") == ControlAsked{.row = 0, .device = ControlDevice::GAMEPAD});
    CHECK(control_asked("settings:controls:8:keys") == ControlAsked{.row = 8, .device = ControlDevice::KEYBOARD});
    // The view's keys are the mouse's motion.
    CHECK_FALSE(control_asked(std::format("settings:controls:{}:keys", MOVE_VIEW)).has_value());
    CHECK_FALSE(control_asked(std::format("settings:controls:{}:keys", control_rows().size())).has_value());
    CHECK_FALSE(control_asked("settings:controls:6:mouse").has_value());
    CHECK_FALSE(control_asked("settings:controls:6").has_value());
    CHECK_FALSE(control_asked("settings:controls:x:keys").has_value());
    CHECK_FALSE(control_asked("settings:controls:reset").has_value());
    CHECK_FALSE(control_asked("settings:sound:ui_audio:5").has_value());
}

TEST_CASE("Reset controls is its button's", "[app]") {
    CHECK(controls_reset_pressed("settings:controls:reset"));
    CHECK_FALSE(controls_reset_pressed("settings:reset"));
}

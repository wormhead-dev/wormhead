// SPDX-License-Identifier: GPL-3.0-or-later
#include <pages/settings_page.hh>

#include <wh/app/settings.hh>
#include <wh/game/match/match_look.hh>
#include <wh/game/world/draw_backend.hh>
#include <wh/rmlui/page_values.hh>
#include <wh/sdl/files/folders.hh>
#include <wh/utils/utf8.hh>

#include <support/temp_folder.hh>

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <format>
#include <fstream>
#include <optional>
#include <regex>
#include <sstream>
#include <string>
#include <tuple>
#include <utility>
#include <variant>
#include <vector>

using wh::app::in_background_chosen;
using wh::app::look_chosen;
using wh::app::modern_loading_chosen;
using wh::app::name_typed;
using wh::app::releases_pressed;
using wh::app::renderer_chosen;
using wh::app::renderer_values;
using wh::app::RendererChosen;
using wh::app::reset_pressed;
using wh::app::screen_chosen;
using wh::app::screen_values;
using wh::app::Settings;
using wh::app::settings_values;
using wh::app::ui_scale_chosen;
using wh::app::ui_scale_now;
using wh::app::volume_chosen;
using wh::app::VolumeChosen;
using wh::app::vsync_chosen;
using Volume = Settings::Sound::Volume;
using Scale = Settings::UI::Scale;
using wh::game::DrawBackend;
using wh::game::LightingLevel;
using wh::game::MatchLook;
using wh::rmlui::PageValue;
using wh::rmlui::PageValues;
using wh::testing::TempFolder;
using wh::utils::utf8_text;

TEST_CASE(
    "by default the Settings sections show no game folder, no name, a window not fullscreen with vsync and the "
    "modern loading screen, half the sound, off in the background, and a match with all its detail, solid tags, "
    "replay info, drop shadow, all effects, Low lighting, particles and bloom on",
    "[app]") {
    CHECK(settings_values(Settings{}) == PageValues{{"game_folder", std::string()},
                                                    {"has_game_folder", false},
                                                    {"game_missing", false},
                                                    {"fullscreen", false},
                                                    {"vsync", true},
                                                    {"modern_loading", true},
                                                    {"player_name", std::string()},
                                                    {"name_length", std::string("15")},
                                                    {"wormnet_name", std::string("Worm")},
                                                    {"wormnet_differs", true},
                                                    {"full_volume", std::string("100")},
                                                    {"volume_step", std::string("5")},
                                                    {"ui_audio", std::string("50")},
                                                    {"ui_music", std::string("50")},
                                                    {"game_volume", std::string("50")},
                                                    {"game_music", std::string("75")},
                                                    {"ui_scale", std::string("AUTOMATIC")},
                                                    {"ui_scale_less", std::string()},
                                                    {"ui_scale_more", std::string("settings:ui-scale:1x")},
                                                    {"ui_scale_next", std::string("settings:ui-scale:1x")},
                                                    {"in_background", false},
                                                    {"detail", std::string("5")},
                                                    {"detail_less", std::string("settings:match:detail:4")},
                                                    {"detail_more", std::string()},
                                                    {"detail_next", std::string("settings:match:detail:0")},
                                                    {"see_through_tags", false},
                                                    {"replay_info", true},
                                                    {"drop_shadow", true},
                                                    {"effects", std::string("ALL")},
                                                    {"effects_less", std::string("settings:match:effects:off")},
                                                    {"effects_more", std::string()},
                                                    {"effects_next", std::string("settings:match:effects:off")},
                                                    {"lighting", std::string("LOW")},
                                                    {"lighting_less", std::string("settings:match:lighting:off")},
                                                    {"lighting_more", std::string("settings:match:lighting:high")},
                                                    {"lighting_next", std::string("settings:match:lighting:high")},
                                                    {"particles", true},
                                                    {"bloom", true},
                                                    {"cpu_draws", false}});
}

TEST_CASE("the General section shows the game folder, and says when the game's files aren't in it", "[app]") {
    const TempFolder temp("wh-app-core-tests");
    Settings settings;
    settings.game.folder = temp.root();
    const PageValues values = settings_values(settings);
    CHECK(values.at("game_folder") == PageValue{utf8_text(temp.root())});
    CHECK(values.at("has_game_folder") == PageValue{true});
    CHECK(values.at("game_missing") == PageValue{true});

    std::filesystem::create_directories(temp.root() / "DATA" / "Gfx");
    std::ofstream(temp.root() / "DATA" / "Gfx" / "Gfx.dir") << "x";
    CHECK(settings_values(settings).at("game_missing") == PageValue{false});
}

TEST_CASE("the General section shows the player's name as it is kept", "[app]") {
    Settings settings;
    settings.player.name =
        "Ola \"Sk\xC5\x82"
        "ad\"";
    CHECK(settings_values(settings).at("player_name") == PageValue{settings.player.name});
}

TEST_CASE("the General section says the name WormNET knows the player by where it isn't the name typed", "[app]") {
    const auto [name, nick, differs] =
        GENERATE(std::tuple("Piotr", "Piotr", false), std::tuple("Piotr \xC5\xBB\xC3\xB3\xC5\x82w", "Piotrw", true),
                 std::tuple("Worm", "Worm", false), std::tuple("-x-", "x-", true));
    CAPTURE(name);
    Settings settings;
    settings.player.name = name;
    const PageValues values = settings_values(settings);
    CHECK(values.at("wormnet_name") == PageValue{std::string(nick)});
    CHECK(values.at("wormnet_differs") == PageValue{differs});
}

TEST_CASE("the name field's text is the name typed, empty too, and no other action is", "[app]") {
    CHECK(name_typed("settings:name:Skipper") == "Skipper");
    CHECK(name_typed("settings:name:Ola: the 2nd") == "Ola: the 2nd");
    CHECK(name_typed("settings:name:") == "");
    CHECK_FALSE(name_typed("settings:name"));
    CHECK_FALSE(name_typed("settings:game-folder"));
    CHECK_FALSE(name_typed("editor:name-0:Skipper"));
    CHECK_FALSE(name_typed(""));
}

TEST_CASE("the Display section shows a fullscreen window", "[app]") {
    Settings settings;
    settings.window.fullscreen = true;
    CHECK(settings_values(settings).at("fullscreen") == PageValue{true});
}

TEST_CASE("the Display section's scale steps from Automatic to 3x, and a press from 3x goes round", "[app]") {
    Settings settings;
    settings.ui.scale = Scale::X1_5;
    PageValues values = settings_values(settings);
    CHECK(values.at("ui_scale") == PageValue{std::string("1.5x")});
    CHECK(values.at("ui_scale_less") == PageValue{std::string("settings:ui-scale:1x")});
    CHECK(values.at("ui_scale_more") == PageValue{std::string("settings:ui-scale:2x")});
    CHECK(values.at("ui_scale_next") == PageValue{std::string("settings:ui-scale:2x")});

    settings.ui.scale = Scale::X3;
    values = settings_values(settings);
    CHECK(values.at("ui_scale") == PageValue{std::string("3x")});
    CHECK(values.at("ui_scale_less") == PageValue{std::string("settings:ui-scale:2.5x")});
    CHECK(values.at("ui_scale_more") == PageValue{std::string()});
    CHECK(values.at("ui_scale_next") == PageValue{std::string("settings:ui-scale:automatic")});
}

TEST_CASE("each step of the Display section's scale asks for the scale it names, and no other action does", "[app]") {
    for (const Scale scale : Settings::UI::SCALES) {
        Settings settings;
        settings.ui.scale = scale;
        const auto next = std::get<std::string>(settings_values(settings).at("ui_scale_next"));
        CAPTURE(next);
        const auto chosen = ui_scale_chosen(next);
        REQUIRE(chosen.has_value());
        CHECK(chosen != scale);
        CHECK(ui_scale_chosen(std::format("settings:ui-scale:{}", Settings::UI::name(scale))) == scale);
    }

    CHECK_FALSE(ui_scale_chosen("settings:ui-scale:"));
    CHECK_FALSE(ui_scale_chosen("settings:ui-scale:4x"));
    CHECK_FALSE(ui_scale_chosen("settings:ui-scale:2X"));
    CHECK_FALSE(ui_scale_chosen("settings:ui-scale"));
    CHECK_FALSE(ui_scale_chosen("settings:sound:ui_audio:5"));
    CHECK_FALSE(ui_scale_chosen(""));
}

TEST_CASE("the Display section shows vsync off, and its stepper asks for on or off", "[app]") {
    Settings settings;
    settings.window.vsync = false;
    CHECK(settings_values(settings).at("vsync") == PageValue{false});
    CHECK(vsync_chosen("settings:vsync:on") == true);
    CHECK(vsync_chosen("settings:vsync:off") == false);
    const char* other =
        GENERATE("settings:vsync:", "settings:vsync:yes", "settings:vsync", "settings:window:fullscreen", "");
    CAPTURE(other);
    CHECK_FALSE(vsync_chosen(other));
}

TEST_CASE("the Display section shows WA's loading screen, and its stepper asks for the modern one or WA's", "[app]") {
    Settings settings;
    settings.window.modern_loading = false;
    CHECK(settings_values(settings).at("modern_loading") == PageValue{false});
    CHECK(modern_loading_chosen("settings:modern-loading:on") == true);
    CHECK(modern_loading_chosen("settings:modern-loading:off") == false);
    const char* other = GENERATE("settings:modern-loading:", "settings:modern-loading:modern",
                                 "settings:modern-loading", "settings:vsync:on", "");
    CAPTURE(other);
    CHECK_FALSE(modern_loading_chosen(other));
}

TEST_CASE("the Display section shows the window's screen, and its stepper asks for the ones beside it", "[app]") {
    const std::vector<std::string> screens{"DELL U2720Q", "LG", "DELL U2720Q (2)"};
    CHECK(screen_values(screens, "DELL U2720Q") == PageValues{{"screen", std::string("DELL U2720Q")},
                                                              {"screen_less", std::string()},
                                                              {"screen_more", std::string("settings:screen:LG")},
                                                              {"screen_next", std::string("settings:screen:LG")}});
    CHECK(screen_values(screens, "LG") == PageValues{{"screen", std::string("LG")},
                                                     {"screen_less", std::string("settings:screen:DELL U2720Q")},
                                                     {"screen_more", std::string("settings:screen:DELL U2720Q (2)")},
                                                     {"screen_next", std::string("settings:screen:DELL U2720Q (2)")}});
    // The last goes round to the first.
    CHECK(screen_values(screens, "DELL U2720Q (2)") ==
          PageValues{{"screen", std::string("DELL U2720Q (2)")},
                     {"screen_less", std::string("settings:screen:LG")},
                     {"screen_more", std::string()},
                     {"screen_next", std::string("settings:screen:DELL U2720Q")}});
}

TEST_CASE("one screen leaves the Screen stepper nothing to ask, and a screen not listed asks for the first", "[app]") {
    const std::vector<std::string> one{"LG"};
    CHECK(screen_values(one, "LG") == PageValues{{"screen", std::string("LG")},
                                                 {"screen_less", std::string()},
                                                 {"screen_more", std::string()},
                                                 {"screen_next", std::string()}});
    const std::vector<std::string> two{"LG", "DELL U2720Q"};
    CHECK(screen_values(two, "Gone") == PageValues{{"screen", std::string("Gone")},
                                                   {"screen_less", std::string()},
                                                   {"screen_more", std::string()},
                                                   {"screen_next", std::string("settings:screen:LG")}});
    CHECK(screen_values({}, "") == PageValues{{"screen", std::string()},
                                              {"screen_less", std::string()},
                                              {"screen_more", std::string()},
                                              {"screen_next", std::string()}});
}

TEST_CASE("the Screen stepper asks for a screen by its whole name", "[app]") {
    CHECK(screen_chosen("settings:screen:DELL U2720Q (2)") == "DELL U2720Q (2)");
    CHECK(screen_chosen("settings:screen:a: b") == "a: b");
    const char* other = GENERATE("settings:screen:", "settings:screen", "settings:vsync:on", "");
    CAPTURE(other);
    CHECK_FALSE(screen_chosen(other));
}

TEST_CASE(
    "the Renderer stepper steps from the CPU through SDL on each GPU driver, and a press from the last goes "
    "round",
    "[app]") {
    const std::vector<std::string> drivers{"vulkan", "direct3d12"};
    const std::string running = "vulkan";
    CHECK(renderer_values(drivers, running, {.backend = DrawBackend::CPU}) ==
          PageValues{{"renderer", std::string("CPU")},
                     {"renderer_less", std::string()},
                     {"renderer_more", std::string("settings:renderer:vulkan")},
                     {"renderer_next", std::string("settings:renderer:vulkan")},
                     {"renderer_now", std::string("Vulkan")},
                     {"renderer_kept", std::string()},
                     {"renderer_restart", false}});
    // SDL's pick is the driver running.
    CHECK(renderer_values(drivers, running, {.backend = DrawBackend::SDL}) ==
          PageValues{{"renderer", std::string("SDL VULKAN")},
                     {"renderer_less", std::string("settings:renderer:cpu")},
                     {"renderer_more", std::string("settings:renderer:direct3d12")},
                     {"renderer_next", std::string("settings:renderer:direct3d12")},
                     {"renderer_now", std::string("Vulkan")},
                     {"renderer_kept", std::string()},
                     {"renderer_restart", false}});
    CHECK(renderer_values(drivers, running, {.backend = DrawBackend::SDL, .gpu_driver = "direct3d12"}) ==
          PageValues{{"renderer", std::string("SDL DX12")},
                     {"renderer_less", std::string("settings:renderer:vulkan")},
                     {"renderer_more", std::string()},
                     {"renderer_next", std::string("settings:renderer:cpu")},
                     {"renderer_now", std::string("Vulkan")},
                     {"renderer_kept", std::string("DX12")},
                     {"renderer_restart", true}});
}

TEST_CASE("the driver kept is taken at the next run, on the CPU too, and the one running needs none", "[app]") {
    const std::vector<std::string> drivers{"vulkan", "direct3d12"};
    const PageValues cpu =
        renderer_values(drivers, "direct3d12", {.backend = DrawBackend::CPU, .gpu_driver = "vulkan"});
    CHECK(cpu.at("renderer") == PageValue{std::string("CPU")});
    CHECK(cpu.at("renderer_now") == PageValue{std::string("DX12")});
    CHECK(cpu.at("renderer_kept") == PageValue{std::string("Vulkan")});
    CHECK(cpu.at("renderer_restart") == PageValue{true});
    CHECK(renderer_values(drivers, "direct3d12", {.backend = DrawBackend::SDL, .gpu_driver = "direct3d12"})
              .at("renderer_restart") == PageValue{false});
}

TEST_CASE(
    "a driver the app doesn't name isn't offered and shows by SDL's name, and one not listed asks for the CPU "
    "next",
    "[app]") {
    const std::vector<std::string> drivers{"metal", "gpu9"};
    const PageValues known = renderer_values(drivers, "metal", {.backend = DrawBackend::SDL});
    CHECK(known.at("renderer") == PageValue{std::string("SDL METAL")});
    CHECK(known.at("renderer_now") == PageValue{std::string("Metal")});
    CHECK(known.at("renderer_more") == PageValue{std::string()});
    CHECK(known.at("renderer_next") == PageValue{std::string("settings:renderer:cpu")});
    CHECK(renderer_values(drivers, "gpu9", {.backend = DrawBackend::CPU}).at("renderer_now") ==
          PageValue{std::string("gpu9")});
    const PageValues unknown = renderer_values(drivers, "metal", {.backend = DrawBackend::SDL, .gpu_driver = "gpu9"});
    CHECK(unknown.at("renderer") == PageValue{std::string("SDL GPU9")});
    CHECK(unknown.at("renderer_kept") == PageValue{std::string("gpu9")});
    CHECK(renderer_values(drivers, "metal", {.backend = DrawBackend::SDL, .gpu_driver = "vulkan"}) ==
          PageValues{{"renderer", std::string("SDL VULKAN")},
                     {"renderer_less", std::string()},
                     {"renderer_more", std::string()},
                     {"renderer_next", std::string("settings:renderer:cpu")},
                     {"renderer_now", std::string("Metal")},
                     {"renderer_kept", std::string("Vulkan")},
                     {"renderer_restart", true}});
    // Before the app knows its drivers.
    CHECK(renderer_values({}, "", {.backend = DrawBackend::SDL}).at("renderer") == PageValue{std::string("SDL")});
}

TEST_CASE("the Renderer stepper asks for the CPU or SDL on a GPU driver, and no other action does", "[app]") {
    CHECK(renderer_chosen("settings:renderer:cpu") == RendererChosen{.backend = DrawBackend::CPU});
    CHECK(renderer_chosen("settings:renderer:direct3d12") ==
          RendererChosen{.backend = DrawBackend::SDL, .gpu_driver = "direct3d12"});
    const char* other = GENERATE("settings:renderer:", "settings:renderer", "settings:screen:LG", "");
    CAPTURE(other);
    CHECK_FALSE(renderer_chosen(other));
}

TEST_CASE("the Match section says the CPU draws the worlds, which have no drop shadow or effects there", "[app]") {
    Settings settings;
    settings.window.backend = DrawBackend::CPU;
    CHECK(settings_values(settings).at("cpu_draws") == PageValue{true});
}

TEST_CASE("the Sound section shows the sound on in the background, and its stepper asks for on or off", "[app]") {
    Settings settings;
    settings.sound.in_background = true;
    CHECK(settings_values(settings).at("in_background") == PageValue{true});
    CHECK(in_background_chosen("settings:sound-in-background:on") == true);
    CHECK(in_background_chosen("settings:sound-in-background:off") == false);
    const char* other = GENERATE("settings:sound-in-background:", "settings:sound-in-background:ON",
                                 "settings:sound-in-background", "settings:sound:ui_audio:5", "");
    CAPTURE(other);
    CHECK_FALSE(in_background_chosen(other));
}

TEST_CASE("the Match section's detail steps from 0 to 5, and a press from 5 goes round", "[app]") {
    Settings settings;
    settings.match.detail = 0;
    PageValues values = settings_values(settings);
    CHECK(values.at("detail") == PageValue{std::string("0")});
    CHECK(values.at("detail_less") == PageValue{std::string()});
    CHECK(values.at("detail_more") == PageValue{std::string("settings:match:detail:1")});
    CHECK(values.at("detail_next") == PageValue{std::string("settings:match:detail:1")});

    settings.match.detail = 3;
    values = settings_values(settings);
    CHECK(values.at("detail") == PageValue{std::string("3")});
    CHECK(values.at("detail_less") == PageValue{std::string("settings:match:detail:2")});
    CHECK(values.at("detail_more") == PageValue{std::string("settings:match:detail:4")});
    CHECK(values.at("detail_next") == PageValue{std::string("settings:match:detail:4")});
}

TEST_CASE(
    "the Match section shows the tags see-through, and the replay info, the drop shadow, the lighting, the effects "
    "and their switches off",
    "[app]") {
    Settings settings;
    settings.match.see_through_tags = true;
    settings.match.replay_info = false;
    settings.match.drop_shadow = false;
    settings.match.lighting = LightingLevel::OFF;
    settings.match.particles = false;
    settings.match.bloom = false;
    const PageValues values = settings_values(settings);
    CHECK(values.at("see_through_tags") == PageValue{true});
    CHECK(values.at("replay_info") == PageValue{false});
    CHECK(values.at("drop_shadow") == PageValue{false});
    CHECK(values.at("effects") == PageValue{std::string("OFF")});
    CHECK(values.at("effects_less") == PageValue{std::string()});
    CHECK(values.at("effects_more") == PageValue{std::string("settings:match:effects:all")});
    CHECK(values.at("effects_next") == PageValue{std::string("settings:match:effects:all")});
    CHECK(values.at("lighting") == PageValue{std::string("OFF")});
    CHECK(values.at("lighting_less") == PageValue{std::string()});
    CHECK(values.at("lighting_more") == PageValue{std::string("settings:match:lighting:low")});
    CHECK(values.at("lighting_next") == PageValue{std::string("settings:match:lighting:low")});
    CHECK(values.at("particles") == PageValue{false});
    CHECK(values.at("bloom") == PageValue{false});
}

TEST_CASE("the Match section's Lighting row shows Off, Low and High and steps between them", "[app]") {
    Settings settings;
    settings.match.lighting = LightingLevel::OFF;
    PageValues values = settings_values(settings);
    CHECK(values.at("lighting") == PageValue{std::string("OFF")});
    CHECK(values.at("lighting_less") == PageValue{std::string()});
    CHECK(values.at("lighting_more") == PageValue{std::string("settings:match:lighting:low")});
    CHECK(values.at("lighting_next") == PageValue{std::string("settings:match:lighting:low")});

    settings.match.lighting = LightingLevel::LOW;
    values = settings_values(settings);
    CHECK(values.at("lighting") == PageValue{std::string("LOW")});
    CHECK(values.at("lighting_less") == PageValue{std::string("settings:match:lighting:off")});
    CHECK(values.at("lighting_more") == PageValue{std::string("settings:match:lighting:high")});
    CHECK(values.at("lighting_next") == PageValue{std::string("settings:match:lighting:high")});

    settings.match.lighting = LightingLevel::HIGH;
    values = settings_values(settings);
    CHECK(values.at("lighting") == PageValue{std::string("HIGH")});
    CHECK(values.at("lighting_less") == PageValue{std::string("settings:match:lighting:low")});
    CHECK(values.at("lighting_more") == PageValue{std::string()});
    CHECK(values.at("lighting_next") == PageValue{std::string("settings:match:lighting:off")});
}

TEST_CASE("the Match section shows the effects SOME when only some of their switches are on", "[app]") {
    Settings settings;
    settings.match.bloom = false;
    const PageValues values = settings_values(settings);
    CHECK(values.at("lighting") == PageValue{std::string("LOW")});
    CHECK(values.at("effects") == PageValue{std::string("SOME")});
    CHECK(values.at("effects_less") == PageValue{std::string("settings:match:effects:off")});
    CHECK(values.at("effects_more") == PageValue{std::string("settings:match:effects:all")});
    CHECK(values.at("effects_next") == PageValue{std::string("settings:match:effects:all")});

    settings.match.lighting = LightingLevel::HIGH;
    CHECK(settings_values(settings).at("effects") == PageValue{std::string("SOME")});
    settings.match.lighting = LightingLevel::OFF;
    settings.match.particles = false;
    CHECK(settings_values(settings).at("effects") == PageValue{std::string("OFF")});
}

TEST_CASE("each of the Match section's steppers asks for the look with its own setting changed", "[app]") {
    const MatchLook now{.detail = 2, .see_through_tags = true, .replay_info = false};
    const auto [action, wanted] = GENERATE_COPY(
        std::pair("settings:match:detail:0", MatchLook{.detail = 0, .see_through_tags = true, .replay_info = false}),
        std::pair("settings:match:detail:5", MatchLook{.detail = 5, .see_through_tags = true, .replay_info = false}),
        std::pair("settings:match:see-through-tags:off",
                  MatchLook{.detail = 2, .see_through_tags = false, .replay_info = false}),
        std::pair("settings:match:see-through-tags:on", now),
        std::pair("settings:match:replay-info:on",
                  MatchLook{.detail = 2, .see_through_tags = true, .replay_info = true}),
        std::pair("settings:match:replay-info:off", now),
        std::pair("settings:match:drop-shadow:off",
                  MatchLook{.detail = 2, .see_through_tags = true, .replay_info = false, .drop_shadow = false}),
        std::pair("settings:match:drop-shadow:on", now),
        std::pair(
            "settings:match:lighting:off",
            MatchLook{.detail = 2, .see_through_tags = true, .replay_info = false, .lighting = LightingLevel::OFF}),
        std::pair("settings:match:lighting:low", now),
        std::pair(
            "settings:match:lighting:high",
            MatchLook{.detail = 2, .see_through_tags = true, .replay_info = false, .lighting = LightingLevel::HIGH}),
        std::pair("settings:match:particles:off",
                  MatchLook{.detail = 2, .see_through_tags = true, .replay_info = false, .particles = false}),
        std::pair("settings:match:particles:on", now),
        std::pair("settings:match:bloom:off",
                  MatchLook{.detail = 2, .see_through_tags = true, .replay_info = false, .bloom = false}),
        std::pair("settings:match:bloom:on", now),
        std::pair("settings:match:effects:off", MatchLook{.detail = 2,
                                                          .see_through_tags = true,
                                                          .replay_info = false,
                                                          .lighting = LightingLevel::OFF,
                                                          .particles = false,
                                                          .bloom = false}),
        std::pair("settings:match:effects:all", MatchLook{.detail = 2,
                                                          .see_through_tags = true,
                                                          .replay_info = false,
                                                          .lighting = LightingLevel::HIGH,
                                                          .particles = true,
                                                          .bloom = true}));
    CAPTURE(action);
    CHECK(look_chosen(action, now) == wanted);
}

TEST_CASE("the Match section's Effects row turns every effect on or off, from any mix", "[app]") {
    const MatchLook mixed{.detail = 2,
                          .see_through_tags = true,
                          .replay_info = false,
                          .lighting = LightingLevel::LOW,
                          .particles = false,
                          .bloom = false};
    const MatchLook off{.detail = 2,
                        .see_through_tags = true,
                        .replay_info = false,
                        .lighting = LightingLevel::OFF,
                        .particles = false,
                        .bloom = false};
    const MatchLook all = {.detail = 2,
                           .see_through_tags = true,
                           .replay_info = false,
                           .lighting = LightingLevel::HIGH,
                           .particles = true,
                           .bloom = true};
    CHECK(look_chosen("settings:match:effects:off", mixed) == off);
    CHECK(look_chosen("settings:match:effects:all", mixed) == all);
}

TEST_CASE("each step of the Match section's detail asks for the level it names", "[app]") {
    for (std::int32_t detail = 0; detail <= MatchLook::MOST_DETAIL; ++detail) {
        Settings settings;
        settings.match.detail = detail;
        const auto next = std::get<std::string>(settings_values(settings).at("detail_next"));
        CAPTURE(next);
        const MatchLook wanted{.detail = detail == MatchLook::MOST_DETAIL ? 0 : detail + 1};
        CHECK(look_chosen(next, settings.match) == wanted);
    }
}

TEST_CASE("no other action, and no detail level out of range, is a look", "[app]") {
    const char* action = GENERATE(
        "settings:match:detail:6", "settings:match:detail:-1", "settings:match:detail:", "settings:match:detail:2x",
        "settings:match:detail", "settings:match:tags:on",
        "settings:match:see-through-tags:", "settings:match:see-through-tags:ON", "settings:match:replay-info:yes",
        "settings:match:drop-shadow:", "settings:match:lighting:", "settings:match:lighting:ON",
        "settings:match:global-illumination:", "settings:match:global-illumination:on",
        "settings:match:lighting:medium", "settings:match:lighting:on",
        "settings:match:particles:", "settings:match:particles:yes", "settings:match:bloom:", "settings:match:bloom:ON",
        "settings:match:effects:", "settings:match:effects:some", "settings:match:effects:ALL",
        "settings:match:", "settings:ui-scale:2x", "match:rules", "");
    CAPTURE(action);
    CHECK_FALSE(look_chosen(action, MatchLook{}));
}

TEST_CASE("the Reset all settings button's press is its action, and no other", "[app]") {
    CHECK(reset_pressed("settings:reset"));
    const char* action =
        GENERATE("settings:reset:", "settings:reset:sure", "settings:resets", "settings:", "reset", "");
    CAPTURE(action);
    CHECK_FALSE(reset_pressed(action));
}

TEST_CASE("the General section's Open button's press is its action, and no other", "[app]") {
    CHECK(releases_pressed("settings:releases"));
    const char* action =
        GENERATE("settings:releases:", "settings:releases:open", "settings:releasess", "settings:", "releases", "");
    CAPTURE(action);
    CHECK_FALSE(releases_pressed(action));
}

TEST_CASE("the Display section's card shows the scale in use to two decimal places at most", "[app]") {
    CHECK(ui_scale_now(1.0F) == "1x");
    CHECK(ui_scale_now(1.0667F) == "1.07x");
    CHECK(ui_scale_now(1.4014F) == "1.4x");
    CHECK(ui_scale_now(1.5F) == "1.5x");
    CHECK(ui_scale_now(2.25F) == "2.25x");
    CHECK(ui_scale_now(3.0F) == "3x");
}

TEST_CASE("the Sound section shows each of the sound's volumes by its name", "[app]") {
    Settings settings;
    settings.sound = {.ui_audio = 0, .ui_music = 40, .game_volume = 100, .game_music = 65};
    const PageValues values = settings_values(settings);
    CHECK(values.at("ui_audio") == PageValue{std::string("0")});
    CHECK(values.at("ui_music") == PageValue{std::string("40")});
    CHECK(values.at("game_volume") == PageValue{std::string("100")});
    CHECK(values.at("game_music") == PageValue{std::string("65")});
}

TEST_CASE("each of the sound's sliders names its volume and the volume it moved to, and no other action does",
          "[app]") {
    CHECK(volume_chosen("settings:sound:ui_audio:0") == VolumeChosen{.which = Volume::UI_AUDIO, .volume = 0});
    CHECK(volume_chosen("settings:sound:ui_music:55") == VolumeChosen{.which = Volume::UI_MUSIC, .volume = 55});
    CHECK(volume_chosen("settings:sound:game_volume:100") == VolumeChosen{.which = Volume::GAME_VOLUME, .volume = 100});
    CHECK(volume_chosen("settings:sound:game_music:75") == VolumeChosen{.which = Volume::GAME_MUSIC, .volume = 75});
    for (const Volume which : Settings::Sound::VOLUMES) {
        CAPTURE(Settings::Sound::name(which));
        CHECK(volume_chosen(std::format("settings:sound:{}:7", Settings::Sound::name(which))) ==
              VolumeChosen{.which = which, .volume = 7});
    }

    // The app holds it to 0 to 100, not this.
    CHECK(volume_chosen("settings:sound:ui_audio:-5") == VolumeChosen{.which = Volume::UI_AUDIO, .volume = -5});
    CHECK_FALSE(volume_chosen("settings:sound:ui_audio:"));
    CHECK_FALSE(volume_chosen("settings:sound:ui_audio"));
    CHECK_FALSE(volume_chosen("settings:sound:ui_audio:5x"));
    CHECK_FALSE(volume_chosen("settings:sound:ui_audio:5:5"));
    CHECK_FALSE(volume_chosen("settings:sound:ui_audio:99999999999"));
    CHECK_FALSE(volume_chosen("settings:sound:volume:55"));
    CHECK_FALSE(volume_chosen("settings:sound::55"));
    CHECK_FALSE(volume_chosen("settings:sound:55"));
    CHECK_FALSE(volume_chosen("replays:play:5"));
    CHECK_FALSE(volume_chosen(""));
}

namespace {

// Each first group of `pattern` in `text`, sorted.
std::vector<std::string> all_named(const std::string& text, const std::regex& pattern) {
    std::vector<std::string> named;
    for (auto found = std::sregex_iterator(text.begin(), text.end(), pattern); found != std::sregex_iterator();
         ++found) {
        named.push_back((*found)[1].str());
    }

    std::ranges::sort(named);
    return named;
}

}  // namespace

TEST_CASE(
    "each Settings section's card has one block for each control's focus-shows, and no other, and its foot "
    "names only its own controls",
    "[app]") {
    const auto [file_name, controls] =
        GENERATE(std::pair("settings-sound.rml", Settings::Sound::VOLUMES.size() + 1),
                 std::pair("settings-display.rml", std::size_t{6}), std::pair("settings-match.rml", std::size_t{8}),
                 std::pair("settings-general.rml", std::size_t{4}));
    CAPTURE(file_name);
    const auto base = wh::sdl::base_folder();
    REQUIRE(base.has_value());
    std::ifstream file(*base / "pages" / file_name);
    REQUIRE(file);
    std::stringstream page;
    page << file.rdbuf();
    const std::string text = page.str();
    const std::size_t card = text.find("class=\"about-card\"");
    const std::size_t foot = text.find("class=\"page-foot\"");
    REQUIRE(foot != std::string::npos);
    REQUIRE(card < foot);

    const std::vector<std::string> shown = all_named(text, std::regex(R"re(focus-shows="settings\.about=([^"]+)")re"));
    const std::regex about_is(R"re(about == '([^']+)')re");
    const std::vector<std::string> blocks = all_named(text.substr(card, foot - card), about_is);
    CHECK(shown.size() == controls);
    CHECK(std::ranges::adjacent_find(shown) == shown.end());
    CHECK(blocks == shown);

    if (std::string_view(file_name) == "settings-match.rml") {
        const std::regex change(R"re(focus-shows="settings\.about=([^"]+)"[^>]*action-hint="Change")re");
        CHECK(all_named(text, change) == shown);
    }

    // The foot's help and hints that follow the lit control each name the
    // one they are for, so a control added doesn't show another's.
    for (const std::string& named : all_named(text.substr(foot), about_is)) {
        CHECK(std::ranges::binary_search(shown, named));
    }

    CHECK(text.find("about !=") == std::string::npos);
}

TEST_CASE("the Match section's page has one Lighting row with its levels and card, and no Global illumination row",
          "[app]") {
    const auto base = wh::sdl::base_folder();
    REQUIRE(base.has_value());
    std::ifstream file(*base / "pages" / "settings-match.rml");
    REQUIRE(file);
    std::string text((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
    CHECK(text.contains("8 settings"));
    CHECK(text.contains("<div>Lighting</div>"));
    CHECK(text.contains("id=\"lighting-cpu\" class=\"note\" data-if=\"cpu_draws\">Needs an SDL renderer"));
    CHECK(text.contains("id=\"lighting\" class=\"face stepper\""));
    CHECK(text.contains("data-attr-action=\"lighting_next\""));
    CHECK(text.contains("data-attr-step-left=\"lighting_less\""));
    CHECK(text.contains("data-attr-step-right=\"lighting_more\""));
    CHECK(text.contains("about == 'lighting'"));
    CHECK(text.contains("<div class=\"about-title\">Lighting</div>"));
    CHECK(text.contains("Off leaves it unlit"));
    CHECK(text.contains("Low gives a dusky ambient light"));
    CHECK(text.contains("High traces lights through the world"));
    CHECK(text.contains("cave shade"));
    CHECK_FALSE(text.contains("Global illumination"));
    CHECK_FALSE(text.contains("global-illumination"));
}

TEST_CASE("the General section marks the folder and Reset buttons for action hints, not the name field", "[app]") {
    const auto base = wh::sdl::base_folder();
    REQUIRE(base.has_value());
    std::ifstream file(*base / "pages" / "settings-general.rml");
    REQUIRE(file);
    std::string text((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());

    const auto tag_with_id = [&text](const char* id) {
        const std::string needle = std::format("id=\"{}\"", id);
        const std::size_t id_at = text.find(needle);
        REQUIRE(id_at != std::string::npos);
        const std::size_t open = text.rfind('<', id_at);
        const std::size_t close = text.find('>', id_at);
        REQUIRE(open != std::string::npos);
        REQUIRE(close != std::string::npos);
        return text.substr(open, close - open + 1);
    };

    const std::string folder = tag_with_id("change-folder");
    CHECK(folder.contains("action=\"settings:game-folder\""));
    CHECK(folder.contains("action-hint=\"Change\""));
    const std::string reset = tag_with_id("reset-settings");
    CHECK(reset.contains("action=\"settings:reset\""));
    CHECK(reset.contains("action-hint=\"Reset\""));
    const std::string releases = tag_with_id("open-releases");
    CHECK(releases.contains("action=\"settings:releases\""));
    CHECK(releases.contains("action-hint=\"Open\""));
    const std::string name = tag_with_id("player-name");
    CHECK(name.contains("action=\"settings:name\""));
    CHECK_FALSE(name.contains("action-hint"));

    const std::size_t foot = text.find("class=\"page-foot\"");
    REQUIRE(foot != std::string::npos);
    CHECK(text.substr(foot).contains("action-hint-target=\"\""));
    CHECK(text.substr(foot).contains("action-hint-label=\"\""));
}

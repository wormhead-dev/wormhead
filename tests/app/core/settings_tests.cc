// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/app/settings.hh>
#include <wh/controls/actions/action.hh>
#include <wh/controls/events/gamepad_button.hh>
#include <wh/controls/events/key.hh>
#include <wh/controls/profile/default_bindings.hh>
#include <wh/game/match/match_look.hh>
#include <wh/game/world/draw_backend.hh>
#include <wh/sound/volume.hh>

#include <support/captured_logs.hh>
#include <support/temp_folder.hh>

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <algorithm>
#include <cstddef>
#include <filesystem>
#include <format>
#include <fstream>
#include <iterator>
#include <string>
#include <string_view>
#include <tuple>
#include <utility>

using wh::app::Settings;
using wh::controls::Action;
using wh::controls::GamepadButton;
using wh::controls::Key;
using wh::game::DrawBackend;
using wh::game::LightingLevel;
using Volume = Settings::Sound::Volume;
using Scale = Settings::UI::Scale;
using wh::testing::CapturedLogs;
using wh::testing::TempFolder;

namespace {

constexpr const char* FILE_NAME = "settings.toml";

void write(const std::filesystem::path& file, std::string_view text) { std::ofstream(file, std::ios::binary) << text; }

std::string contents(const std::filesystem::path& file) {
    std::ifstream stream(file, std::ios::binary);
    return {std::istreambuf_iterator<char>(stream), std::istreambuf_iterator<char>()};
}

}  // namespace

TEST_CASE(
    "saved settings are a [game], a [hosting], a [match], a [player], a [sound], a [ui] and a [window] table "
    "that load back the same",
    "[app]") {
    const TempFolder temp("wh-app-core-tests");
    const std::filesystem::path file = temp.root() / FILE_NAME;
    Settings settings;
    settings.window = {.width = 1024,
                       .height = 600,
                       .maximized = true,
                       .fullscreen = true,
                       .vsync = false,
                       .screen = "DELL U2720Q",
                       .screen_id = R"(\\?\DISPLAY#DELA0A4#5&1a2b3c4&0&UID4353)",
                       .backend = DrawBackend::CPU,
                       .gpu_driver = "direct3d12",
                       .modern_loading = false};
    settings.sound = {.ui_audio = 40, .ui_music = 30, .game_volume = 20, .game_music = 60, .in_background = true};
    settings.ui.scale = Scale::X2_5;
    settings.player.name = "Skipper";
    settings.hosting.wormnat2 = false;
    settings.match = {.detail = 3,
                      .see_through_tags = false,
                      .replay_info = true,
                      .energy_bars = false,
                      .drop_shadow = false,
                      .lighting = LightingLevel::HIGH,
                      .particles = false,
                      .bloom = false};

    REQUIRE(settings.save(file).has_value());
    CHECK(contents(file) ==
          "[game]\nfolder = \"\"\n\n"
          "[hosting]\nwormnat2 = false\n\n"
          "[match]\nbloom = false\ndetail = 3\ndrop_shadow = false\nenergy_bars = false\nglobal_illumination = "
          "true\nlighting = true\nparticles = "
          "false\n"
          "replay_info = true\nsee_through_tags = false\n\n"
          "[player]\nname = \"Skipper\"\n\n"
          "[sound]\ngame_music = 60\ngame_volume = 20\nin_background = true\nui_audio = 40\nui_music = 30\n\n"
          "[ui]\nscale = \"2.5x\"\n\n"
          "[window]\nbackend = \"cpu\"\nfullscreen = true\ngpu_driver = \"direct3d12\"\nheight = 600\n"
          "maximized = true\nmodern_loading = false\nscreen = \"DELL U2720Q\"\n"
          "screen_id = \"\\\\\\\\?\\\\DISPLAY#DELA0A4#5&1a2b3c4&0&UID4353\"\nvsync = false\nwidth = 1024\n");
    CHECK(Settings::load(file) == settings);
}

TEST_CASE("the player's name is saved escaped and loads back the same", "[app]") {
    const TempFolder temp("wh-app-core-tests");
    const std::filesystem::path file = temp.root() / FILE_NAME;
    Settings settings;
    settings.player.name = GENERATE(as<std::string>{}, "",
                                    "Ola \"Sk\xC5\x82"
                                    "ad\" \\o/");
    CAPTURE(settings.player.name);
    REQUIRE(settings.save(file).has_value());
    CHECK(Settings::load(file) == settings);
}

TEST_CASE("a player's name missing or of the wrong type is none", "[app]") {
    const TempFolder temp("wh-app-core-tests");
    const std::filesystem::path file = temp.root() / FILE_NAME;
    const CapturedLogs logs;

    SECTION("missing") {
        write(file, "[player]\n");
        CHECK(Settings::load(file).player.name.empty());
        CHECK(logs.warnings().empty());
    }

    SECTION("of the wrong type") {
        write(file, "[player]\nname = 7\n");
        CHECK(Settings::load(file).player.name.empty());
        CHECK(logs.warnings().size() == 1);
    }
}

TEST_CASE("a name is cut after 15 letters, each kept whole, as the file has it", "[app]") {
    STATIC_CHECK(Settings::Player::MAX_NAME_LENGTH == std::size_t{15});
    // The 15th letter is ł, of two bytes.
    const std::string fifteen = std::string(14, 'a') + "\xC5\x82";
    const auto [name, kept] = GENERATE_COPY(
        // Letters after the 15th go.
        std::pair(fifteen + "bcdef", fifteen),
        // A two-byte letter as the 16th goes whole, not half of it.
        std::pair(std::string(15, 'a') + "\xC5\x82", std::string(15, 'a')),
        // 15 letters stay as they are.
        std::pair(fifteen, fifteen));
    CAPTURE(name);

    const TempFolder temp("wh-app-core-tests");
    const std::filesystem::path file = temp.root() / FILE_NAME;
    write(file, std::format("[player]\nname = \"{}\"\n", name));
    CHECK(Settings::load(file).player.name == kept);
}

TEST_CASE("the game folder is saved escaped and loads back the same", "[app]") {
    const TempFolder temp("wh-app-core-tests");
    const std::filesystem::path file = temp.root() / FILE_NAME;
    Settings settings;

    SECTION("with backslashes") {
        settings.game.folder = "C:\\Games\\Worms Armageddon";
        REQUIRE(settings.save(file).has_value());
        CHECK(contents(file).starts_with("[game]\nfolder = \"C:\\\\Games\\\\Worms Armageddon\"\n"));
    }

    SECTION("with quotes and a letter outside ASCII") {
        settings.game.folder = std::filesystem::path(u8"Gry/\"Robaki\" \u0142");
        REQUIRE(settings.save(file).has_value());
    }

    CHECK(Settings::load(file) == settings);
}

TEST_CASE("a first run, with no file yet, has the default settings", "[app]") {
    const TempFolder temp("wh-app-core-tests");
    CHECK(Settings::load(temp.root() / FILE_NAME) == Settings{});
}

TEST_CASE("a broken file gives the default settings", "[app]") {
    const TempFolder temp("wh-app-core-tests");
    const std::filesystem::path file = temp.root() / FILE_NAME;
    write(file, "[window\nwidth = 1024\n");
    CHECK(Settings::load(file) == Settings{});
}

TEST_CASE("a value missing, of the wrong type or out of range takes its default", "[app]") {
    const TempFolder temp("wh-app-core-tests");
    const std::filesystem::path file = temp.root() / FILE_NAME;
    const Settings::Window defaults;
    const CapturedLogs logs;

    // As a file an earlier version wrote, without the values added since: no
    // mistake to warn of.
    SECTION("missing") {
        write(file, "[window]\nheight = 600\n");
        CHECK(Settings::load(file).window ==
              Settings::Window{.width = defaults.width, .height = 600, .maximized = defaults.maximized});
        CHECK(logs.warnings().empty());
    }

    SECTION("of the wrong type") {
        write(file, "[window]\nwidth = 1024.0\nheight = \"tall\"\nmaximized = 1\nfullscreen = \"yes\"\nscreen = 2\n");
        CHECK(Settings::load(file).window == defaults);
        CHECK(logs.warnings().size() == 5);
    }

    SECTION("out of range") {
        write(file, "[window]\nwidth = 10\nheight = 100000\nmaximized = true\nfullscreen = true\n");
        CHECK(Settings::load(file).window ==
              Settings::Window{
                  .width = defaults.width, .height = defaults.height, .maximized = true, .fullscreen = true});
        CHECK(logs.warnings().size() == 2);
    }
}

TEST_CASE(
    "the worlds are drawn by SDL on the driver SDL picks by default, and when missing, unknown or of the wrong "
    "type",
    "[app]") {
    const TempFolder temp("wh-app-core-tests");
    const std::filesystem::path file = temp.root() / FILE_NAME;
    const CapturedLogs logs;
    const auto [text, warnings] = GENERATE(std::pair("", 0U), std::pair("[window]\nwidth = 1024\n", 0U),
                                           std::pair("[window]\nbackend = \"gpu\"\n", 1U),
                                           std::pair("[window]\nbackend = 1\ngpu_driver = 2\n", 2U));
    CAPTURE(text);
    write(file, text);
    const Settings::Window loaded = Settings::load(file).window;
    CHECK(loaded.backend == DrawBackend::SDL);
    CHECK(loaded.gpu_driver.empty());
    CHECK(logs.warnings().size() == warnings);
}

TEST_CASE("a game folder missing or of the wrong type is none", "[app]") {
    const TempFolder temp("wh-app-core-tests");
    const std::filesystem::path file = temp.root() / FILE_NAME;

    const CapturedLogs logs;

    SECTION("missing") {
        write(file, "[window]\nwidth = 1024\n");
        CHECK(Settings::load(file).game.folder.empty());
        CHECK(logs.warnings().empty());
    }

    SECTION("of the wrong type") {
        write(file, "[game]\nfolder = 5\n");
        CHECK(Settings::load(file).game.folder.empty());
        CHECK_FALSE(logs.warnings().empty());
    }
}

TEST_CASE("settings that can't be written say so", "[app]") {
    const TempFolder temp("wh-app-core-tests");
    const std::filesystem::path not_a_folder = temp.root() / "not-a-folder";
    write(not_a_folder, "x");
    CHECK_FALSE(Settings{}.save(not_a_folder / FILE_NAME).has_value());
}

TEST_CASE(
    "each of the sound's volumes is half by default, a match's music WA's share, and so when missing, of the "
    "wrong type or out of range",
    "[app]") {
    const TempFolder temp("wh-app-core-tests");
    const std::filesystem::path file = temp.root() / FILE_NAME;
    for (const Volume which : Settings::Sound::VOLUMES) {
        CAPTURE(Settings::Sound::name(which));
        CHECK(Settings{}.sound.volume(which) ==
              (which == Volume::GAME_MUSIC ? wh::sound::MATCH_MUSIC_VOLUME : Settings::Sound::DEFAULT_VOLUME));
    }

    CHECK(Settings::Sound::DEFAULT_VOLUME == Settings::Sound::FULL_VOLUME / 2);
    CHECK(wh::sound::MATCH_MUSIC_VOLUME == 75);

    // Missing, as from a file written before the sound had its volumes, it
    // is no mistake to warn of; the others are.
    const Volume which = GENERATE(Volume::UI_AUDIO, Volume::UI_MUSIC, Volume::GAME_VOLUME, Volume::GAME_MUSIC);
    const std::string name(Settings::Sound::name(which));
    const auto [value, warned] = GENERATE(std::pair("", false), std::pair("40.0", true), std::pair("\"loud\"", true),
                                          std::pair("-1", true), std::pair("101", true));
    CAPTURE(name, value);
    const std::string_view given = value;
    write(file,
          given.empty() ? std::string("[window]\nwidth = 1024\n") : std::format("[sound]\n{} = {}\n", name, given));
    const CapturedLogs logs;
    CHECK(Settings::load(file).sound == Settings::Sound{});
    const auto about_volume = [&name](const wh::testing::Logged& entry) {
        return entry.text.find("sound." + name) != std::string::npos;
    };
    CHECK(std::ranges::any_of(logs.warnings(), about_volume) == warned);
}

TEST_CASE("each of the sound's volumes loads from silent to full, under its own name", "[app]") {
    const TempFolder temp("wh-app-core-tests");
    const std::filesystem::path file = temp.root() / FILE_NAME;
    const Volume which = GENERATE(Volume::UI_AUDIO, Volume::UI_MUSIC, Volume::GAME_VOLUME, Volume::GAME_MUSIC);
    const int volume = GENERATE(0, Settings::Sound::VOLUME_STEP, 70, Settings::Sound::FULL_VOLUME);
    CAPTURE(Settings::Sound::name(which), volume);
    write(file, std::format("[sound]\n{} = {}\n", Settings::Sound::name(which), volume));
    Settings::Sound loaded;
    loaded.volume(which) = volume;
    CHECK(Settings::load(file).sound == loaded);
}

TEST_CASE("a volume between the sliders' steps loads on the nearer one, and says so without a warning", "[app]") {
    const TempFolder temp("wh-app-core-tests");
    const std::filesystem::path file = temp.root() / FILE_NAME;
    const Volume which = GENERATE(Volume::UI_AUDIO, Volume::UI_MUSIC, Volume::GAME_VOLUME, Volume::GAME_MUSIC);
    const auto [given, loaded] = GENERATE(std::pair(73, 75), std::pair(72, 70), std::pair(1, 0), std::pair(99, 100));
    CAPTURE(Settings::Sound::name(which), given);
    write(file, std::format("[sound]\n{} = {}\n", Settings::Sound::name(which), given));
    const CapturedLogs logs;
    Settings::Sound expected;
    expected.volume(which) = loaded;
    CHECK(Settings::load(file).sound == expected);
    CHECK(logs.warnings().empty());
    const auto about_step = [](const wh::testing::Logged& entry) {
        return entry.text.find("between the sliders' steps") != std::string::npos;
    };
    CHECK(std::ranges::count_if(logs.logged(), about_step) == 1);
}

TEST_CASE("a volume is held to 0 to full and to the sliders' steps", "[app]") {
    CHECK(Settings::Sound::held(-5) == 0);
    CHECK(Settings::Sound::held(0) == 0);
    CHECK(Settings::Sound::held(2) == 0);
    CHECK(Settings::Sound::held(3) == Settings::Sound::VOLUME_STEP);
    CHECK(Settings::Sound::held(72) == 70);
    CHECK(Settings::Sound::held(73) == 75);
    CHECK(Settings::Sound::held(Settings::Sound::FULL_VOLUME) == Settings::Sound::FULL_VOLUME);
    CHECK(Settings::Sound::held(150) == Settings::Sound::FULL_VOLUME);
}

TEST_CASE("the sound is off in the background by default, and when missing or of the wrong type", "[app]") {
    const TempFolder temp("wh-app-core-tests");
    const std::filesystem::path file = temp.root() / FILE_NAME;
    const CapturedLogs logs;
    const auto [text, warnings] = GENERATE(std::pair("", 0U), std::pair("[sound]\nui_audio = 40\n", 0U),
                                           std::pair("[sound]\nin_background = 1\n", 1U));
    CAPTURE(text);
    write(file, text);
    CHECK_FALSE(Settings::load(file).sound.in_background);
    CHECK(logs.warnings().size() == warnings);
}

TEST_CASE("the modern way into a match is on by default, and when missing or of the wrong type", "[app]") {
    const TempFolder temp("wh-app-core-tests");
    const std::filesystem::path file = temp.root() / FILE_NAME;
    const CapturedLogs logs;
    const auto [text, warnings] = GENERATE(std::pair("", 0U), std::pair("[window]\nvsync = false\n", 0U),
                                           std::pair("[window]\nmodern_loading = \"classic\"\n", 1U));
    CAPTURE(text);
    write(file, text);
    CHECK(Settings::load(file).window.modern_loading);
    CHECK(logs.warnings().size() == warnings);
}

TEST_CASE("a game hosted in a WormNET room goes through WormNAT2 by default, and when missing or of the wrong type",
          "[app]") {
    const TempFolder temp("wh-app-core-tests");
    const std::filesystem::path file = temp.root() / FILE_NAME;
    const CapturedLogs logs;
    const auto [text, warnings] =
        GENERATE(std::pair("", 0U), std::pair("[hosting]\n", 0U), std::pair("[hosting]\nwormnat2 = 0\n", 1U));
    CAPTURE(text);
    write(file, text);
    CHECK(Settings::load(file).hosting.wormnat2);
    CHECK(logs.warnings().size() == warnings);
}

TEST_CASE("a match's look is WA's defaults with the drop shadow and effects on, also when missing or of the wrong type",
          "[app]") {
    const TempFolder temp("wh-app-core-tests");
    const std::filesystem::path file = temp.root() / FILE_NAME;
    const wh::game::MatchLook defaults;
    CHECK(defaults.drop_shadow);
    CHECK(defaults.lighting == LightingLevel::LOW);
    CHECK(defaults.particles);
    CHECK(defaults.bloom);
    const CapturedLogs logs;
    const auto [text, warnings] =
        GENERATE(std::pair("", 0U), std::pair("[match]\n", 0U),
                 std::pair("[match]\ndetail = 2.0\nsee_through_tags = 0\nreplay_info = \"no\"\ndrop_shadow = 1\n"
                           "energy_bars = 0\nlighting = 1\nglobal_illumination = 1\nparticles = \"yes\"\nbloom = 1\n",
                           9U));
    CAPTURE(text);
    write(file, text);
    CHECK(Settings::load(file).match == defaults);
    CHECK(logs.warnings().size() == warnings);
}

TEST_CASE("lighting is Low by default, old lighting switches load its level, and a bad value warns", "[app]") {
    const TempFolder temp("wh-app-core-tests");
    const std::filesystem::path file = temp.root() / FILE_NAME;
    const CapturedLogs logs;
    CHECK(Settings{}.match.lighting == LightingLevel::LOW);

    const auto [text, wanted, warnings] =
        GENERATE(std::tuple("", LightingLevel::LOW, 0U), std::tuple("[match]\n", LightingLevel::LOW, 0U),
                 std::tuple("[match]\nlighting = true\nglobal_illumination = false\n", LightingLevel::LOW, 0U),
                 std::tuple("[match]\nlighting = false\nglobal_illumination = false\n", LightingLevel::OFF, 0U),
                 std::tuple("[match]\nlighting = true\nglobal_illumination = true\n", LightingLevel::HIGH, 0U),
                 std::tuple("[match]\nlighting = false\nglobal_illumination = true\n", LightingLevel::HIGH, 0U),
                 std::tuple("[match]\nglobal_illumination = true\n", LightingLevel::HIGH, 0U),
                 std::tuple("[match]\nlighting = 1\n", LightingLevel::LOW, 1U),
                 std::tuple("[match]\nglobal_illumination = 1\n", LightingLevel::LOW, 1U));
    CAPTURE(text);
    write(file, text);
    CHECK(Settings::load(file).match.lighting == wanted);
    CHECK(logs.warnings().size() == warnings);
}

TEST_CASE("each lighting level saves and loads back, normalized to the old switch keys", "[app]") {
    const TempFolder temp("wh-app-core-tests");
    const std::filesystem::path file = temp.root() / FILE_NAME;
    const auto [level, lighting, global_illumination] =
        GENERATE(std::tuple(LightingLevel::OFF, false, false), std::tuple(LightingLevel::LOW, true, false),
                 std::tuple(LightingLevel::HIGH, true, true));
    CAPTURE(lighting, global_illumination);
    Settings settings;
    settings.match.lighting = level;
    REQUIRE(settings.save(file).has_value());
    const std::string saved = contents(file);
    CHECK(saved.contains(std::format("global_illumination = {}\n", global_illumination ? "true" : "false")));
    CHECK(saved.contains(std::format("lighting = {}\n", lighting ? "true" : "false")));
    CHECK(Settings::load(file).match.lighting == level);
}

TEST_CASE("the detail level loads from 0 to the most, and out of range takes the most", "[app]") {
    const TempFolder temp("wh-app-core-tests");
    const std::filesystem::path file = temp.root() / FILE_NAME;
    const CapturedLogs logs;
    const auto [detail, loaded, warnings] = GENERATE(std::tuple(0, 0, 0U), std::tuple(4, 4, 0U), std::tuple(5, 5, 0U),
                                                     std::tuple(-1, 5, 1U), std::tuple(6, 5, 1U));
    CAPTURE(detail);
    write(file, std::format("[match]\ndetail = {}\n", detail));
    CHECK(Settings::load(file).match.detail == loaded);
    CHECK(logs.warnings().size() == warnings);
}

TEST_CASE("a table of the file that is a value warns, and its values load as their defaults", "[app]") {
    const TempFolder temp("wh-app-core-tests");
    const std::filesystem::path file = temp.root() / FILE_NAME;
    const auto [text, table] =
        GENERATE(std::pair("sound = 5\n", "sound"), std::pair("window = true\n", "window"),
                 std::pair("game = 5\n", "game"), std::pair("ui = \"2x\"\n", "ui"),
                 std::pair("player = \"Skipper\"\n", "player"), std::pair("hosting = true\n", "hosting"),
                 std::pair("match = 2\n", "match"), std::pair("controls = 2\n", "controls"));
    CAPTURE(text);
    write(file, text);
    const CapturedLogs logs;
    CHECK(Settings::load(file) == Settings{});
    const auto about_table = [table](const wh::testing::Logged& entry) {
        return entry.text.find(std::format("{} should be a table", table)) != std::string::npos;
    };
    CHECK(std::ranges::count_if(logs.warnings(), about_table) == 1);
}

TEST_CASE(
    "settings reset are a first run's, but for the game folder, the name, the WormNAT2 switch, and the "
    "window's size and screen",
    "[app]") {
    Settings settings;
    settings.game.folder = "C:/Games/Worms Armageddon";
    settings.player.name = "Piotr";
    settings.hosting.wormnat2 = false;
    settings.window = {.width = 1600,
                       .height = 900,
                       .maximized = true,
                       .fullscreen = true,
                       .vsync = false,
                       .screen = "LG",
                       .screen_id = "LG's monitor",
                       .backend = DrawBackend::CPU,
                       .gpu_driver = "vulkan",
                       .modern_loading = false};
    settings.ui.scale = Scale::X2;
    settings.sound = {.ui_audio = 10, .ui_music = 20, .game_volume = 30, .game_music = 40, .in_background = true};
    settings.match = {.detail = 2,
                      .see_through_tags = true,
                      .replay_info = false,
                      .lighting = LightingLevel::HIGH,
                      .particles = false,
                      .bloom = false};

    Settings wanted;
    wanted.game = settings.game;
    wanted.player = settings.player;
    wanted.hosting = settings.hosting;
    wanted.window = {.width = 1600, .height = 900, .maximized = true, .screen = "LG", .screen_id = "LG's monitor"};
    CHECK(settings.reset() == wanted);
    CHECK(Settings{}.reset() == Settings{});
}

TEST_CASE("each of the sound's volumes has a name of its own", "[app]") {
    CHECK(Settings::Sound::name(Volume::UI_AUDIO) == "ui_audio");
    CHECK(Settings::Sound::name(Volume::UI_MUSIC) == "ui_music");
    CHECK(Settings::Sound::name(Volume::GAME_VOLUME) == "game_volume");
    CHECK(Settings::Sound::name(Volume::GAME_MUSIC) == "game_music");
}

TEST_CASE("the interface's scale is automatic by default, and when missing, of the wrong type or unknown", "[app]") {
    const TempFolder temp("wh-app-core-tests");
    const std::filesystem::path file = temp.root() / FILE_NAME;
    const CapturedLogs logs;
    CHECK(Settings{}.ui.scale == Scale::AUTOMATIC);

    SECTION("missing") {
        write(file, "[ui]\n");
        CHECK(Settings::load(file).ui.scale == Scale::AUTOMATIC);
        CHECK(logs.warnings().empty());
    }

    SECTION("of the wrong type or unknown") {
        const auto* text = GENERATE("[ui]\nscale = 2\n", "[ui]\nscale = \"4x\"\n", "[ui]\nscale = \"Automatic\"\n");
        CAPTURE(text);
        write(file, text);
        CHECK(Settings::load(file).ui.scale == Scale::AUTOMATIC);
        CHECK(logs.warnings().size() == 1);
    }
}

TEST_CASE("each of the interface's scales loads back under its own name", "[app]") {
    const TempFolder temp("wh-app-core-tests");
    const std::filesystem::path file = temp.root() / FILE_NAME;
    for (const Scale scale : Settings::UI::SCALES) {
        CAPTURE(Settings::UI::name(scale));
        write(file, std::format("[ui]\nscale = \"{}\"\n", Settings::UI::name(scale)));
        CHECK(Settings::load(file).ui.scale == scale);
    }
}

TEST_CASE("each of the interface's scales has a name and its pixels a dp, and Automatic has none", "[app]") {
    const auto [scale, name, pixels] =
        GENERATE(std::tuple(Scale::AUTOMATIC, "automatic", 0.0F), std::tuple(Scale::X1, "1x", 1.0F),
                 std::tuple(Scale::X1_5, "1.5x", 1.5F), std::tuple(Scale::X2, "2x", 2.0F),
                 std::tuple(Scale::X2_5, "2.5x", 2.5F), std::tuple(Scale::X3, "3x", 3.0F));
    CHECK(Settings::UI::name(scale) == name);
    if (scale == Scale::AUTOMATIC) {
        CHECK_FALSE(Settings::UI::pixels_a_dp(scale).has_value());
    } else {
        CHECK(Settings::UI::pixels_a_dp(scale) == pixels);
    }
}

TEST_CASE("the controls are wh-controls' defaults, and the file keeps only the actions changed from them", "[app]") {
    const TempFolder temp("wh-app-core-tests");
    const std::filesystem::path file = temp.root() / FILE_NAME;
    Settings settings;
    CHECK(settings.controls.bindings == wh::controls::default_bindings());
    settings.controls.bindings.bind(Action::JUMP, {{.control = Key::SPACE}, {.control = GamepadButton::NORTH}});
    settings.controls.bindings.bind(Action::BACKFLIP, {});

    REQUIRE(settings.save(file).has_value());
    CHECK(contents(file).starts_with("[controls]\nbackflip = \"\"\njump = \"Space, Gamepad.North\"\n\n[game]\n"));
    CHECK(Settings::load(file) == settings);
}

TEST_CASE("a control of no action, or whose keys don't read, warns and leaves its action as it was", "[app]") {
    const TempFolder temp("wh-app-core-tests");
    const std::filesystem::path file = temp.root() / FILE_NAME;
    const CapturedLogs logs;
    const auto text = GENERATE("[controls]\nfly = \"Space\"\n", "[controls]\njump = \"NoSuchKey\"\n",
                               "[controls]\njump = 5\n", "controls = 5\n");
    CAPTURE(text);
    write(file, text);
    CHECK(Settings::load(file).controls == Settings::Controls{});
    CHECK(logs.warnings().size() == 1);
}

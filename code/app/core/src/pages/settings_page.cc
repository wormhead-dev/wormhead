// SPDX-License-Identifier: GPL-3.0-or-later
#include <pages/settings_page.hh>

#include <pages/controls_page.hh>
#include <pages/field_text.hh>

#include <wh/app/game_files.hh>
#include <wh/game/world/draw_backend.hh>
#include <wh/protocol/wormnet/irc.hh>
#include <wh/utils/utf8.hh>

#include <spdlog/spdlog.h>

#include <algorithm>
#include <array>
#include <charconv>
#include <cstddef>
#include <cstdint>
#include <format>
#include <iterator>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <system_error>
#include <vector>

namespace wh::app {

namespace {

// A slider's action, before its volume's name, a colon and the volume it
// moved to: "settings:sound:ui_music:55".
constexpr std::string_view SOUND_ACTION = "settings:sound:";

// The Display section's stepper's action, before the scale's name:
// "settings:ui-scale:2x".
constexpr std::string_view UI_SCALE_ACTION = "settings:ui-scale:";

// The General section's name field's action, before the text typed in it:
// "settings:name:Piotr".
constexpr std::string_view NAME_ACTION = "settings:name:";

// The Display section's Screen stepper's action, before the screen's name:
// "settings:screen:DELL U2720Q".
constexpr std::string_view SCREEN_ACTION = "settings:screen:";

// The Display section's Renderer stepper's action, before "cpu" or SDL's
// name for a GPU driver: "settings:renderer:vulkan".
constexpr std::string_view RENDERER_ACTION = "settings:renderer:";
constexpr std::string_view CPU_RENDERER = "cpu";

// A GPU driver the Renderer stepper offers: SDL's name for it, and what the
// card calls it, its API's short name.
struct NamedDriver {
    std::string_view sdl;
    std::string_view shown;
};

// The GPU drivers the stepper offers, of those SDL has: one SDL adds later
// stays off it until it is named here.
constexpr std::array<NamedDriver, 3> NAMED_DRIVERS{{
    {.sdl = "vulkan", .shown = "Vulkan"},
    {.sdl = "direct3d12", .shown = "DX12"},
    {.sdl = "metal", .shown = "Metal"},
}};

// The Display section's V-sync stepper's action, before "on" or "off".
constexpr std::string_view VSYNC_ACTION = "settings:vsync:";

// The Display section's Loading screen stepper's action, before "on" for
// the modern way into a match or "off" for WA's loading screen.
constexpr std::string_view MODERN_LOADING_ACTION = "settings:modern-loading:";

// The Sound section's stepper's action, before "on" or "off".
constexpr std::string_view IN_BACKGROUND_ACTION = "settings:sound-in-background:";

// The Match section's detail stepper's action, before the level:
// "settings:match:detail:3".
constexpr std::string_view DETAIL_ACTION = "settings:match:detail:";

// The Match section's other steppers' actions, before "on" or "off".
constexpr std::string_view TAGS_ACTION = "settings:match:see-through-tags:";
constexpr std::string_view REPLAY_INFO_ACTION = "settings:match:replay-info:";
constexpr std::string_view DROP_SHADOW_ACTION = "settings:match:drop-shadow:";
constexpr std::string_view LIGHTING_ACTION = "settings:match:lighting:";
constexpr std::string_view PARTICLES_ACTION = "settings:match:particles:";
constexpr std::string_view BLOOM_ACTION = "settings:match:bloom:";

// The Match section's Effects stepper's actions, turning every effect off or
// all of them on.
constexpr std::string_view EFFECTS_OFF_ACTION = "settings:match:effects:off";
constexpr std::string_view EFFECTS_ALL_ACTION = "settings:match:effects:all";
constexpr std::array EFFECT_SWITCHES{&game::MatchLook::particles, &game::MatchLook::bloom};
constexpr std::array LIGHTING_LEVELS{game::LightingLevel::OFF, game::LightingLevel::LOW, game::LightingLevel::HIGH};

// The General section's Reset all settings button's action.
constexpr std::string_view RESET_ACTION = "settings:reset";

// The General section's Open button for the releases page.
constexpr std::string_view RELEASES_ACTION = "settings:releases";

// The model's value that says where that button is.
constexpr std::string_view RESET_STEP = "reset_step";

// The text of the model that names the lit setting.
constexpr std::string_view ABOUT = "about";

// The text of the model that shows the scale in use.
constexpr std::string_view UI_SCALE_NOW = "ui_scale_now";

// The text of the model that says why the game folder's built-in schemes
// don't read.
constexpr std::string_view UNREAD_SCHEMES = "unread_schemes";

// The whole number that is all of `digits`.
std::optional<int> whole_number(std::string_view digits) {
    int number = 0;
    const char* const end = std::to_address(digits.end());
    const auto [parsed, error] = std::from_chars(std::to_address(digits.begin()), end, number);
    if (error != std::errc() || parsed != end) {
        return std::nullopt;
    }

    return number;
}

// Whether `action` is `named` and then "on" or "off": which, or none.
std::optional<bool> switched(std::string_view action, std::string_view named) {
    if (!action.starts_with(named)) {
        return std::nullopt;
    }

    const std::string_view to = action.substr(named.size());
    if (to == "on" || to == "off") {
        return to == "on";
    }

    return std::nullopt;
}

std::string detail_action(std::int32_t detail) { return std::format("{}{}", DETAIL_ACTION, detail); }

std::string lighting_action(game::LightingLevel level) {
    return std::format("{}{}", LIGHTING_ACTION, game::lighting_name(level));
}

std::string lighting_text(game::LightingLevel level) {
    std::string text(game::lighting_name(level));
    std::ranges::transform(text, text.begin(), [](char letter) {
        return letter >= 'a' && letter <= 'z' ? static_cast<char>(letter - 'a' + 'A') : letter;
    });
    return text;
}

std::string screen_action(std::string_view name) { return std::format("{}{}", SCREEN_ACTION, name); }

std::string renderer_action(std::string_view choice) { return std::format("{}{}", RENDERER_ACTION, choice); }

// The stepper's name for SDL's GPU driver `driver`, if it offers it.
const NamedDriver* named_driver(std::string_view driver) {
    const auto found = std::ranges::find(NAMED_DRIVERS, driver, &NamedDriver::sdl);
    return found == NAMED_DRIVERS.end() ? nullptr : &*found;
}

// What the card calls SDL's GPU driver `driver`: its API's short name, or
// SDL's name for one the app doesn't offer.
std::string driver_text(std::string_view driver) {
    const NamedDriver* named = named_driver(driver);
    return std::string(named != nullptr ? named->shown : driver);
}

// What the Renderer stepper shows of `choice`, the CPU or a driver, in
// capitals as the other steppers show their words; SDL alone before the
// app knows its driver.
std::string renderer_text(std::string_view choice) {
    if (choice == CPU_RENDERER) {
        return "CPU";
    }

    if (choice.empty()) {
        return "SDL";
    }

    std::string text = std::format("SDL {}", driver_text(choice));
    std::ranges::transform(text, text.begin(), [](char letter) {
        return letter >= 'a' && letter <= 'z' ? static_cast<char>(letter - 'a' + 'A') : letter;
    });
    return text;
}

std::string ui_scale_action(Settings::UI::Scale scale) {
    return std::format("{}{}", UI_SCALE_ACTION, Settings::UI::name(scale));
}

// What the stepper shows: its name, but for AUTOMATIC in capitals, as the
// window's stepper shows its own words.
std::string ui_scale_text(Settings::UI::Scale scale) {
    return scale == Settings::UI::Scale::AUTOMATIC ? std::string("AUTOMATIC") : std::string(Settings::UI::name(scale));
}

}  // namespace

rmlui::PageValues settings_values(const Settings& settings) {
    const std::string wormnet_name = protocol::wormnet::irc::nick_from(settings.player.name);
    const auto& folder = settings.game.folder;
    rmlui::PageValues values{
        {"game_folder", utils::utf8_text(folder)},
        {"has_game_folder", !folder.empty()},
        {"game_missing", !folder.empty() && !has_game_files(folder)},
        {"fullscreen", settings.window.fullscreen},
        {"vsync", settings.window.vsync},
        {"modern_loading", settings.window.modern_loading},
        {"player_name", settings.player.name},
        {"name_length", std::to_string(Settings::Player::MAX_NAME_LENGTH)},
        {"wormnet_name", wormnet_name},
        {"wormnet_differs", wormnet_name != settings.player.name},
        {"full_volume", std::to_string(Settings::Sound::FULL_VOLUME)},
        {"volume_step", std::to_string(Settings::Sound::VOLUME_STEP)},
    };
    for (const Settings::Sound::Volume which : Settings::Sound::VOLUMES) {
        values.emplace(Settings::Sound::name(which), std::to_string(settings.sound.volume(which)));
    }

    const auto& scales = Settings::UI::SCALES;
    const auto place = static_cast<std::size_t>(std::ranges::find(scales, settings.ui.scale) - scales.begin());
    const bool last = place + 1 == scales.size();
    values.emplace("ui_scale", ui_scale_text(settings.ui.scale));
    values.emplace("ui_scale_less", place == 0 ? std::string() : ui_scale_action(scales.at(place - 1)));
    values.emplace("ui_scale_more", last ? std::string() : ui_scale_action(scales.at(place + 1)));
    values.emplace("ui_scale_next", ui_scale_action(scales.at(last ? 0 : place + 1)));

    const std::int32_t detail = settings.match.detail;
    const bool most = detail >= game::MatchLook::MOST_DETAIL;
    values.emplace("detail", std::to_string(detail));
    values.emplace("detail_less", detail <= 0 ? std::string() : detail_action(detail - 1));
    values.emplace("detail_more", most ? std::string() : detail_action(detail + 1));
    values.emplace("detail_next", detail_action(most ? 0 : detail + 1));
    values.emplace("in_background", settings.sound.in_background);
    values.emplace("see_through_tags", settings.match.see_through_tags);
    values.emplace("replay_info", settings.match.replay_info);
    values.emplace("drop_shadow", settings.match.drop_shadow);
    const auto effect_on = [&](bool game::MatchLook::* effect) { return settings.match.*effect; };
    const bool any_effects = settings.match.lighting_on() || std::ranges::any_of(EFFECT_SWITCHES, effect_on);
    const bool all_effects = settings.match.lighting_on() && std::ranges::all_of(EFFECT_SWITCHES, effect_on);
    values.emplace("effects", all_effects ? "ALL" : any_effects ? "SOME" : "OFF");
    values.emplace("effects_less", any_effects ? std::string(EFFECTS_OFF_ACTION) : std::string());
    values.emplace("effects_more", all_effects ? std::string() : std::string(EFFECTS_ALL_ACTION));
    values.emplace("effects_next", all_effects ? std::string(EFFECTS_OFF_ACTION) : std::string(EFFECTS_ALL_ACTION));
    const auto level =
        static_cast<std::size_t>(std::ranges::find(LIGHTING_LEVELS, settings.match.lighting) - LIGHTING_LEVELS.begin());
    const bool least = level == 0;
    const bool greatest = level + 1 == LIGHTING_LEVELS.size();
    values.emplace("lighting", lighting_text(settings.match.lighting));
    values.emplace("lighting_less", least ? std::string() : lighting_action(LIGHTING_LEVELS.at(level - 1)));
    values.emplace("lighting_more", greatest ? std::string() : lighting_action(LIGHTING_LEVELS.at(level + 1)));
    values.emplace("lighting_next", lighting_action(LIGHTING_LEVELS.at(greatest ? 0 : level + 1)));
    values.emplace("particles", settings.match.particles);
    values.emplace("bloom", settings.match.bloom);
    values.emplace("cpu_draws", settings.window.backend == game::DrawBackend::CPU);
    return values;
}

rmlui::PageValues renderer_values(std::span<const std::string> drivers, const std::string& running,
                                  const Settings::Window& window) {
    std::vector<std::string> choices{std::string(CPU_RENDERER)};
    std::ranges::copy_if(drivers, std::back_inserter(choices),
                         [](const std::string& driver) { return named_driver(driver) != nullptr; });
    const std::string& driver = window.gpu_driver.empty() ? running : window.gpu_driver;
    const std::string current = window.backend == game::DrawBackend::CPU ? std::string(CPU_RENDERER) : driver;
    const auto found = std::ranges::find(choices, current);
    const bool listed = found != choices.end();
    const auto place = static_cast<std::size_t>(found - choices.begin());
    const bool last = listed && place + 1 == choices.size();
    return {
        {"renderer", renderer_text(current)},
        {"renderer_less", !listed || place == 0 ? std::string() : renderer_action(choices[place - 1])},
        {"renderer_more", !listed || last ? std::string() : renderer_action(choices[place + 1])},
        {"renderer_next", renderer_action(choices[!listed || last ? 0 : place + 1])},
        {"renderer_now", driver_text(running)},
        {"renderer_kept", driver_text(window.gpu_driver)},
        {"renderer_restart", !window.gpu_driver.empty() && window.gpu_driver != running},
    };
}

rmlui::PageValues screen_values(std::span<const std::string> names, const std::string& current) {
    const auto found = std::ranges::find(names, current);
    if (found == names.end()) {
        return {
            {"screen", current},
            {"screen_less", std::string()},
            {"screen_more", std::string()},
            {"screen_next", names.empty() ? std::string() : screen_action(names.front())},
        };
    }

    const auto place = static_cast<std::size_t>(found - names.begin());
    const bool last = place + 1 == names.size();
    return {
        {"screen", current},
        {"screen_less", place == 0 ? std::string() : screen_action(names[place - 1])},
        {"screen_more", last ? std::string() : screen_action(names[place + 1])},
        {"screen_next", names.size() == 1 ? std::string() : screen_action(names[last ? 0 : place + 1])},
    };
}

std::expected<void, std::string> add_settings_model(rmlui::UI& ui, const Settings& settings) {
    rmlui::PageValues values = settings_values(settings);
    values.merge(screen_values({}, std::string()));
    values.merge(controls_values(settings.controls.bindings, std::nullopt));
    values.merge(renderer_values({}, std::string(), settings.window));
    values.emplace(ABOUT, std::string());
    values.emplace(UI_SCALE_NOW, ui_scale_now(ui.scale()));
    values.emplace(RESET_STEP, std::string());
    values.emplace(UNREAD_SCHEMES, std::string());
    return ui.add_model(SETTINGS_MODEL, values);
}

void show_unread_schemes(rmlui::UI& ui, const std::string& why) {
    if (const auto set = ui.set_value(SETTINGS_MODEL, UNREAD_SCHEMES, why); !set) {
        spdlog::error("the General section can't show why the built-in schemes don't read: {}", set.error());
    }
}

void show_settings(rmlui::UI& ui, const Settings& settings) {
    for (const auto& [name, value] : settings_values(settings)) {
        if (const auto set = ui.set_value(SETTINGS_MODEL, name, value); !set) {
            spdlog::error("the Settings sections can't show {}: {}", name, set.error());
        }
    }
}

void show_screens(rmlui::UI& ui, std::span<const std::string> names, const std::string& current) {
    for (const auto& [name, value] : screen_values(names, current)) {
        if (const auto set = ui.set_value(SETTINGS_MODEL, name, value); !set) {
            spdlog::error("the Display section can't show {}: {}", name, set.error());
        }
    }
}

void show_renderers(rmlui::UI& ui, std::span<const std::string> drivers, const std::string& running,
                    const Settings::Window& window) {
    for (const auto& [name, value] : renderer_values(drivers, running, window)) {
        if (const auto set = ui.set_value(SETTINGS_MODEL, name, value); !set) {
            spdlog::error("the Display section can't show {}: {}", name, set.error());
        }
    }
}

void show_reset_step(rmlui::UI& ui, ResetStep step) {
    std::string text;
    switch (step) {
    case ResetStep::NONE:
        break;
    case ResetStep::ASKED:
        text = "asked";
        break;
    case ResetStep::DONE:
        text = "done";
        break;
    }

    if (const auto set = ui.set_value(SETTINGS_MODEL, RESET_STEP, std::move(text)); !set) {
        spdlog::error("the General section can't show {}: {}", RESET_STEP, set.error());
    }
}

std::string ui_scale_now(float pixels_a_dp) {
    std::string text = std::format("{:.2f}", pixels_a_dp);
    while (text.ends_with('0')) {
        text.pop_back();
    }

    if (text.ends_with('.')) {
        text.pop_back();
    }

    return text + "x";
}

void show_ui_scale_now(rmlui::UI& ui) {
    if (const auto set = ui.set_value(SETTINGS_MODEL, UI_SCALE_NOW, ui_scale_now(ui.scale())); !set) {
        spdlog::error("the Display section can't show the scale in use: {}", set.error());
    }
}

std::optional<VolumeChosen> volume_chosen(std::string_view action) {
    if (!action.starts_with(SOUND_ACTION)) {
        return std::nullopt;
    }

    const std::string_view named = action.substr(SOUND_ACTION.size());
    const std::size_t colon = named.find(':');
    if (colon == std::string_view::npos) {
        return std::nullopt;
    }

    const auto& volumes = Settings::Sound::VOLUMES;
    const auto which = std::ranges::find(volumes, named.substr(0, colon), &Settings::Sound::name);
    const std::optional<int> volume = whole_number(named.substr(colon + 1));
    if (which == volumes.end() || !volume) {
        return std::nullopt;
    }

    return VolumeChosen{.which = *which, .volume = *volume};
}

std::optional<std::string> name_typed(std::string_view action) { return field_text(action, NAME_ACTION); }

std::optional<Settings::UI::Scale> ui_scale_chosen(std::string_view action) {
    if (!action.starts_with(UI_SCALE_ACTION)) {
        return std::nullopt;
    }

    const auto& scales = Settings::UI::SCALES;
    const auto chosen = std::ranges::find(scales, action.substr(UI_SCALE_ACTION.size()), &Settings::UI::name);
    if (chosen == scales.end()) {
        return std::nullopt;
    }

    return *chosen;
}

std::optional<std::string> screen_chosen(std::string_view action) {
    if (!action.starts_with(SCREEN_ACTION) || action.size() == SCREEN_ACTION.size()) {
        return std::nullopt;
    }

    return std::string(action.substr(SCREEN_ACTION.size()));
}

std::optional<RendererChosen> renderer_chosen(std::string_view action) {
    if (!action.starts_with(RENDERER_ACTION) || action.size() == RENDERER_ACTION.size()) {
        return std::nullopt;
    }

    const std::string_view choice = action.substr(RENDERER_ACTION.size());
    if (choice == CPU_RENDERER) {
        return RendererChosen{.backend = game::DrawBackend::CPU, .gpu_driver = {}};
    }

    return RendererChosen{.backend = game::DrawBackend::SDL, .gpu_driver = std::string(choice)};
}

std::optional<bool> vsync_chosen(std::string_view action) { return switched(action, VSYNC_ACTION); }

std::optional<bool> modern_loading_chosen(std::string_view action) { return switched(action, MODERN_LOADING_ACTION); }

std::optional<bool> in_background_chosen(std::string_view action) { return switched(action, IN_BACKGROUND_ACTION); }

bool reset_pressed(std::string_view action) { return action == RESET_ACTION; }

bool releases_pressed(std::string_view action) { return action == RELEASES_ACTION; }

std::optional<game::MatchLook> look_chosen(std::string_view action, const game::MatchLook& now) {
    game::MatchLook look = now;
    if (action.starts_with(DETAIL_ACTION)) {
        const std::optional<int> detail = whole_number(action.substr(DETAIL_ACTION.size()));
        if (!detail || *detail < 0 || *detail > game::MatchLook::MOST_DETAIL) {
            return std::nullopt;
        }

        look.detail = *detail;
        return look;
    }

    if (const auto tags = switched(action, TAGS_ACTION)) {
        look.see_through_tags = *tags;
        return look;
    }

    if (const auto info = switched(action, REPLAY_INFO_ACTION)) {
        look.replay_info = *info;
        return look;
    }

    if (const auto shadow = switched(action, DROP_SHADOW_ACTION)) {
        look.drop_shadow = *shadow;
        return look;
    }

    if (action.starts_with(LIGHTING_ACTION)) {
        const std::string_view named = action.substr(LIGHTING_ACTION.size());
        const auto found = std::ranges::find_if(
            LIGHTING_LEVELS, [named](game::LightingLevel level) { return game::lighting_name(level) == named; });
        if (found == LIGHTING_LEVELS.end()) {
            return std::nullopt;
        }

        look.lighting = *found;
        return look;
    }

    if (const auto particles = switched(action, PARTICLES_ACTION)) {
        look.particles = *particles;
        return look;
    }

    if (const auto bloom = switched(action, BLOOM_ACTION)) {
        look.bloom = *bloom;
        return look;
    }

    if (action == EFFECTS_OFF_ACTION || action == EFFECTS_ALL_ACTION) {
        const bool on = action == EFFECTS_ALL_ACTION;
        look.lighting = on ? game::LightingLevel::HIGH : game::LightingLevel::OFF;
        for (const auto effect : EFFECT_SWITCHES) {
            look.*effect = on;
        }
        return look;
    }

    return std::nullopt;
}

}  // namespace wh::app

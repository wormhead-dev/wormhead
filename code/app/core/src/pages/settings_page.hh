// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <pages/reset_step.hh>

#include <wh/app/settings.hh>
#include <wh/game/match/match_look.hh>
#include <wh/game/world/draw_backend.hh>
#include <wh/rmlui/page_values.hh>
#include <wh/rmlui/ui.hh>

#include <expected>
#include <optional>
#include <span>
#include <string>
#include <string_view>

namespace wh::app {

// The data model the Settings sections (pages/settings-*.rml) read.
inline constexpr std::string_view SETTINGS_MODEL = "settings";
// The model's `about` while the General section's Reset all settings button
// is lit.
inline constexpr std::string_view RESET_ABOUT = "reset";

// What the Settings sections show of `settings`: `game_folder`, the game's
// folder as text; `has_game_folder`, whether one is set; `game_missing`,
// whether one is set without the game's files in it; `player_name`, the
// player's name, with `name_length`, the most letters it has, as text, and
// `wormnet_name`, the nick WormNET knows them by, with `wormnet_differs`,
// whether it isn't the name itself; `fullscreen`, whether the window is;
// `vsync`, whether its frames wait for the screen's refresh;
// `modern_loading`, whether the way into a match is WORMHEAD's own, on the
// SDL renderer, rather than WA's loading screen; `ui_scale`, the
// interface's scale as the Display section shows it, and the actions of its
// stepper, `ui_scale_less` and `ui_scale_more` for the scale before and after
// it, empty at either end, and `ui_scale_next` for the one after it that goes
// round to the first; each of the sound's volumes as text, by its name:
// `ui_audio`, `ui_music`, `game_volume` and `game_music`; as text too, the
// sliders' top, `full_volume`, and their step, `volume_step`;
// `in_background`, whether the sound plays on in the background; and how a
// match is drawn: `detail`, its detail level as text, with its stepper's
// actions as the scale's, `detail_less`, `detail_more` and `detail_next`;
// `see_through_tags`, `replay_info`, `drop_shadow`, `particles` and `bloom`,
// whether they are on; `lighting`, the lighting level as "OFF", "LOW" or
// "HIGH", with its stepper's actions as the detail's, `lighting_less`,
// `lighting_more` and `lighting_next`, where the next cycles Off to Low to
// High to Off; `effects`, whether the effects are all off, all on or some of
// them on, as "OFF", "ALL" or "SOME" (Low and High count as lighting on),
// with its stepper's actions as the scale's, `effects_less`, `effects_more`
// and `effects_next`; and `cpu_draws`, whether the CPU draws the worlds, which
// have no drop shadow or effects.
[[nodiscard]] rmlui::PageValues settings_values(const Settings& settings);

// What the Display section's Screen stepper shows of the screens connected,
// `names` (sdl::screen_names), with the window on `current`: `screen`, its
// name, and its actions as the scale's, `screen_less` and `screen_more` for
// the screens before and after it, empty at either end, and `screen_next`
// for the one after it that goes round to the first, empty with one screen.
// Where the window's screen isn't among them, both ends are empty and the
// next is the first.
[[nodiscard]] rmlui::PageValues screen_values(std::span<const std::string> names, const std::string& current);

// What the Display section's Renderer stepper shows, with SDL's GPU drivers
// `drivers` (sdl::gpu_drivers) and the app running on `running`, of the
// renderer `window` keeps: `renderer`, the CPU or SDL on a driver, as
// "CPU" or "SDL VULKAN"; its actions as the scale's, `renderer_less` and
// `renderer_more` for the choices before and after it, empty at either end,
// and `renderer_next` for the one after it that goes round to the first;
// `renderer_now`, the driver running, as "Vulkan"; `renderer_kept`, the
// driver kept, as "DX12", empty for SDL's pick; and `renderer_restart`,
// whether that is another than the one running, which the app takes at its
// next run, on the CPU too, whose menus run on it. The CPU comes first, then
// the drivers in their order, of them only Vulkan, DX12 and Metal: one the
// app doesn't name shows by SDL's name, and isn't offered. Where the
// renderer kept isn't among them, both ends are empty and the next is the
// first.
[[nodiscard]] rmlui::PageValues renderer_values(std::span<const std::string> drivers, const std::string& running,
                                                const Settings::Window& window);

// The Settings sections' model, holding `settings`; `about`, the text that
// names the lit setting, empty: the pages set it themselves as the focus
// moves, so a card tells about it; and `ui_scale_now`, the scale `ui` draws
// at, as show_ui_scale_now gives it; no screens, until show_screens; the
// renderer with no GPU driver, until show_renderers; the settings'
// controls, none asked (controls_values); the Reset all settings button at
// NONE; and `unread_schemes` empty, until show_unread_schemes. Made once,
// before a page that reads it shows.
[[nodiscard]] std::expected<void, std::string> add_settings_model(rmlui::UI& ui, const Settings& settings);

// The settings as they are now, for the Settings sections to show.
void show_settings(rmlui::UI& ui, const Settings& settings);

// The General section says `why` the game folder's built-in schemes don't
// read under the folder; nothing when `why` is empty.
void show_unread_schemes(rmlui::UI& ui, const std::string& why);

// The screens as they are now, as screen_values gives them, for the Display
// section's Screen stepper.
void show_screens(rmlui::UI& ui, std::span<const std::string> names, const std::string& current);

// The renderer as renderer_values gives it, for the Display section's
// Renderer stepper.
void show_renderers(rmlui::UI& ui, std::span<const std::string> drivers, const std::string& running,
                    const Settings::Window& window);

// The General section's Reset all settings button at `step`: `reset_step`,
// "", "asked" or "done".
void show_reset_step(rmlui::UI& ui, ResetStep step);

// `pixels_a_dp` as the Display section's card shows the scale in use, to
// two decimal places at most: "1.4x", "2.25x", "2x".
[[nodiscard]] std::string ui_scale_now(float pixels_a_dp);

// The scale `ui` draws at now, for the Display section's card.
void show_ui_scale_now(rmlui::UI& ui);

// What one of the Sound section's sliders asks for: its volume, moved to `volume`.
struct VolumeChosen {
    Settings::Sound::Volume which = Settings::Sound::Volume::UI_AUDIO;
    int volume = 0;

    bool operator==(const VolumeChosen&) const = default;
};

// The volume one of the Sound section's sliders asks for; none for any other action.
// A slider keeps to 0 to 100, but what it asks is not held to it here.
[[nodiscard]] std::optional<VolumeChosen> volume_chosen(std::string_view action);

// The name the General section's field holds as the player types; none for
// any other action.
[[nodiscard]] std::optional<std::string> name_typed(std::string_view action);

// The scale the Display section's stepper asks for; none for any other action.
[[nodiscard]] std::optional<Settings::UI::Scale> ui_scale_chosen(std::string_view action);

// The screen the Display section's Screen stepper asks for, by its name;
// none for any other action.
[[nodiscard]] std::optional<std::string> screen_chosen(std::string_view action);

// What the Display section's Renderer stepper asks for: the backend, and on
// SDL the GPU driver, by SDL's name for it; with the CPU the driver kept
// stays, and `gpu_driver` is empty.
struct RendererChosen {
    game::DrawBackend backend = game::DrawBackend::SDL;
    std::string gpu_driver{};

    bool operator==(const RendererChosen&) const = default;
};

// The renderer the Display section's Renderer stepper asks for; none for any
// other action.
[[nodiscard]] std::optional<RendererChosen> renderer_chosen(std::string_view action);

// Whether the Display section's V-sync stepper asks for vsync; none for any
// other action.
[[nodiscard]] std::optional<bool> vsync_chosen(std::string_view action);

// Whether the Display section's Loading screen stepper asks for the modern
// way into a match (true) or WA's loading screen (false); none for any other
// action.
[[nodiscard]] std::optional<bool> modern_loading_chosen(std::string_view action);

// Whether the Sound section's stepper asks for the sound in the background;
// none for any other action.
[[nodiscard]] std::optional<bool> in_background_chosen(std::string_view action);

// Whether `action` is a press of the General section's Reset all settings
// button, which asks on its first press and resets on the one after.
[[nodiscard]] bool reset_pressed(std::string_view action);

// Whether `action` is a press of the General section's Open button for the
// releases page.
[[nodiscard]] bool releases_pressed(std::string_view action);

// The look one of the Match section's steppers asks for: `now` with its
// setting changed. None for any other action, and for a detail level out of
// range.
[[nodiscard]] std::optional<game::MatchLook> look_chosen(std::string_view action, const game::MatchLook& now);

}  // namespace wh::app

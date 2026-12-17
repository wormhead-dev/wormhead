// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/app/settings.hh>

#include <wh/controls/actions/action.hh>
#include <wh/controls/actions/binding_set.hh>
#include <wh/controls/actions/bindings_text.hh>
#include <wh/controls/profile/default_bindings.hh>
#include <wh/game/world/draw_backend.hh>
#include <wh/utils/utf8.hh>

#include <spdlog/spdlog.h>

#include <toml++/toml.hpp>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <format>
#include <fstream>
#include <optional>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

namespace wh::app {

namespace {

// A side outside these is a broken value, not a size anyone chose.
constexpr std::int64_t MIN_WINDOW_SIDE = 64;
constexpr std::int64_t MAX_WINDOW_SIDE = 16384;

// A byte of UTF-8 whose first two bits are 10 goes on with the letter
// before it.
constexpr unsigned char UTF8_CONTINUATION_BITS = 0xC0;
constexpr unsigned char UTF8_CONTINUATION = 0x80;

// The file's tables, each holding its own values.
constexpr std::array<std::string_view, 8> TABLES{"window", "sound",   "ui",    "game",
                                                 "player", "hosting", "match", "controls"};

// Each volume's name and where Settings::Sound keeps it.
struct VolumeField {
    Settings::Sound::Volume which;
    std::string_view name;
    int Settings::Sound::* member;
};

// In the order of Settings::Sound::Volume, which indexes it.
constexpr std::array VOLUME_FIELDS{
    VolumeField{.which = Settings::Sound::Volume::UI_AUDIO, .name = "ui_audio", .member = &Settings::Sound::ui_audio},
    VolumeField{.which = Settings::Sound::Volume::UI_MUSIC, .name = "ui_music", .member = &Settings::Sound::ui_music},
    VolumeField{
        .which = Settings::Sound::Volume::GAME_VOLUME, .name = "game_volume", .member = &Settings::Sound::game_volume},
    VolumeField{
        .which = Settings::Sound::Volume::GAME_MUSIC, .name = "game_music", .member = &Settings::Sound::game_music},
};

static_assert(VOLUME_FIELDS.size() == Settings::Sound::VOLUMES.size());

// Whether each volume is at its own index, both here and in VOLUMES.
constexpr bool in_order() {
    for (std::size_t index = 0; index < VOLUME_FIELDS.size(); ++index) {
        if (static_cast<std::size_t>(VOLUME_FIELDS.at(index).which) != index ||
            Settings::Sound::VOLUMES.at(index) != VOLUME_FIELDS.at(index).which) {
            return false;
        }
    }

    return true;
}

static_assert(in_order());

// Each scale's name and its pixels a dp, in the order of
// Settings::UI::Scale, which indexes it.
struct ScaleField {
    Settings::UI::Scale scale;
    std::string_view name;
    std::optional<float> pixels_a_dp;
};

constexpr std::array SCALE_FIELDS{
    ScaleField{.scale = Settings::UI::Scale::AUTOMATIC, .name = "automatic", .pixels_a_dp = std::nullopt},
    ScaleField{.scale = Settings::UI::Scale::X1, .name = "1x", .pixels_a_dp = 1.0F},
    ScaleField{.scale = Settings::UI::Scale::X1_5, .name = "1.5x", .pixels_a_dp = 1.5F},
    ScaleField{.scale = Settings::UI::Scale::X2, .name = "2x", .pixels_a_dp = 2.0F},
    ScaleField{.scale = Settings::UI::Scale::X2_5, .name = "2.5x", .pixels_a_dp = 2.5F},
    ScaleField{.scale = Settings::UI::Scale::X3, .name = "3x", .pixels_a_dp = 3.0F},
};

static_assert(SCALE_FIELDS.size() == Settings::UI::SCALES.size());

constexpr bool scales_in_order() {
    for (std::size_t index = 0; index < SCALE_FIELDS.size(); ++index) {
        if (static_cast<std::size_t>(SCALE_FIELDS.at(index).scale) != index ||
            Settings::UI::SCALES.at(index) != SCALE_FIELDS.at(index).scale) {
            return false;
        }
    }

    return true;
}

static_assert(scales_in_order());

const ScaleField& field_of(Settings::UI::Scale scale) { return SCALE_FIELDS.at(static_cast<std::size_t>(scale)); }

const VolumeField& field_of(Settings::Sound::Volume which) { return VOLUME_FIELDS.at(static_cast<std::size_t>(which)); }

// Whether `path` isn't in the file: one an earlier version wrote has none
// of the values added since, so that is no mistake to warn of.
template <typename Fallback>
bool missing(const toml::table& table, std::string_view path, const Fallback& fallback) {
    if (table.at_path(path)) {
        return false;
    }

    spdlog::info("settings: no {}; using {}", path, fallback);
    return true;
}

int window_side(const toml::table& table, std::string_view path, int fallback) {
    if (missing(table, path, fallback)) {
        return fallback;
    }

    const std::optional<std::int64_t> side = table.at_path(path).value_exact<std::int64_t>();
    if (side && *side >= MIN_WINDOW_SIDE && *side <= MAX_WINDOW_SIDE) {
        return static_cast<int>(*side);
    }

    spdlog::warn("settings: {} should be a whole number from {} to {}; using {}", path, MIN_WINDOW_SIDE,
                 MAX_WINDOW_SIDE, fallback);
    return fallback;
}

std::int32_t race_delay_setting(const toml::table& table, std::string_view path, std::int32_t fallback) {
    if (missing(table, path, fallback)) {
        return fallback;
    }

    const std::optional<std::int64_t> value = table.at_path(path).value_exact<std::int64_t>();
    if (value && *value >= LEAST_RACE_DELAY && *value <= MOST_RACE_DELAY) {
        return static_cast<std::int32_t>(*value);
    }

    spdlog::warn("settings: {} should be a whole number from {} to {}; using {}", path, LEAST_RACE_DELAY,
                 MOST_RACE_DELAY, fallback);
    return fallback;
}

std::int32_t detail(const toml::table& table, std::string_view path, std::int32_t fallback) {
    if (missing(table, path, fallback)) {
        return fallback;
    }

    const std::optional<std::int64_t> value = table.at_path(path).value_exact<std::int64_t>();
    if (value && *value >= 0 && *value <= game::MatchLook::MOST_DETAIL) {
        return static_cast<std::int32_t>(*value);
    }

    spdlog::warn("settings: {} should be a whole number from 0 to {}; using {}", path, game::MatchLook::MOST_DETAIL,
                 fallback);
    return fallback;
}

int volume(const toml::table& table, std::string_view path, int fallback) {
    if (missing(table, path, fallback)) {
        return fallback;
    }

    const std::optional<std::int64_t> value = table.at_path(path).value_exact<std::int64_t>();
    if (value && *value >= 0 && *value <= Settings::Sound::FULL_VOLUME) {
        // As by hand, or from a step size the sliders no longer have.
        const auto read = static_cast<int>(*value);
        const int held = Settings::Sound::held(read);
        if (held != read) {
            spdlog::info("settings: {} {} is between the sliders' steps; using {}", path, read, held);
        }

        return held;
    }

    spdlog::warn("settings: {} should be a whole number from 0 to {}; using {}", path, Settings::Sound::FULL_VOLUME,
                 fallback);
    return fallback;
}

bool flag(const toml::table& table, std::string_view path, bool fallback) {
    if (missing(table, path, fallback)) {
        return fallback;
    }

    const std::optional<bool> value = table.at_path(path).value_exact<bool>();
    if (value) {
        return *value;
    }

    spdlog::warn("settings: {} should be true or false; using {}", path, fallback);
    return fallback;
}

Settings::UI::Scale scale(const toml::table& table, std::string_view path, Settings::UI::Scale fallback) {
    const std::string_view fallback_name = Settings::UI::name(fallback);
    if (missing(table, path, fallback_name)) {
        return fallback;
    }

    const std::optional<std::string> text = table.at_path(path).value_exact<std::string>();
    if (text) {
        const auto named = std::ranges::find(SCALE_FIELDS, *text, &ScaleField::name);
        if (named != SCALE_FIELDS.end()) {
            return named->scale;
        }
    }

    spdlog::warn("settings: {} should be \"automatic\", \"1x\", \"1.5x\", \"2x\", \"2.5x\" or \"3x\"; using {}", path,
                 fallback_name);
    return fallback;
}

// The settings file's names for the backends.
constexpr std::string_view SDL_BACKEND = "sdl";
constexpr std::string_view CPU_BACKEND = "cpu";

std::string_view backend_name(game::DrawBackend backend) {
    return backend == game::DrawBackend::CPU ? CPU_BACKEND : SDL_BACKEND;
}

game::DrawBackend backend(const toml::table& table, std::string_view path, game::DrawBackend fallback) {
    if (missing(table, path, backend_name(fallback))) {
        return fallback;
    }

    const std::optional<std::string> text = table.at_path(path).value_exact<std::string>();
    if (text == CPU_BACKEND) {
        return game::DrawBackend::CPU;
    }

    if (text == SDL_BACKEND) {
        return game::DrawBackend::SDL;
    }

    spdlog::warn("settings: {} should be \"{}\" or \"{}\"; using {}", path, SDL_BACKEND, CPU_BACKEND,
                 backend_name(fallback));
    return fallback;
}

std::filesystem::path folder(const toml::table& table, std::string_view path) {
    if (missing(table, path, "none")) {
        return {};
    }

    const std::optional<std::string> text = table.at_path(path).value_exact<std::string>();
    if (!text) {
        spdlog::warn("settings: {} should be text; using none", path);
        return {};
    }

    return utils::utf8_path(*text);
}

// `name`, UTF-8, cut after a name's most letters, each kept whole.
std::string cut_name(std::string_view name) {
    std::size_t letters = 0;
    for (std::size_t at = 0; at < name.size(); ++at) {
        if ((static_cast<unsigned char>(name[at]) & UTF8_CONTINUATION_BITS) == UTF8_CONTINUATION) {
            continue;
        }

        if (letters == Settings::Player::MAX_NAME_LENGTH) {
            return std::string(name.substr(0, at));
        }

        ++letters;
    }

    return std::string(name);
}

std::string text(const toml::table& table, std::string_view path) {
    if (missing(table, path, "none")) {
        return {};
    }

    std::optional<std::string> value = table.at_path(path).value_exact<std::string>();
    if (!value) {
        spdlog::warn("settings: {} should be text; using none", path);
        return {};
    }

    return *std::move(value);
}

// The [controls] table's actions over wh-controls' defaults.
controls::BindingSet bindings(const toml::table& table) {
    controls::BindingSet set = controls::default_bindings();
    const toml::table* changed = table["controls"].as_table();
    if (changed == nullptr) {
        return set;
    }

    for (const auto& [key, node] : *changed) {
        const std::optional<controls::Action> action = controls::action_named(key.str());
        if (!action) {
            spdlog::warn("settings: controls.{} is no action; left out", key.str());
            continue;
        }

        const std::optional<std::string> text = node.value_exact<std::string>();
        auto triggers = text ? std::optional(controls::parse_triggers(*text)) : std::nullopt;
        if (!triggers || !*triggers) {
            spdlog::warn(
                "settings: controls.{} should be a line of keys and buttons, as \"Return, Gamepad.South\"; "
                "using its default",
                key.str());
            continue;
        }

        set.bind(*action, **std::move(triggers));
    }

    return set;
}

// The actions of `set` that aren't wh-controls' defaults, each as its line.
toml::table changed_bindings(const controls::BindingSet& set) {
    const controls::BindingSet defaults = controls::default_bindings();
    toml::table changed;
    for (std::size_t index = 0; index < controls::ACTION_COUNT; ++index) {
        const auto action = static_cast<controls::Action>(index);
        if (!std::ranges::equal(set.triggers(action), defaults.triggers(action))) {
            changed.insert(controls::action_name(action), controls::triggers_text(set.triggers(action)));
        }
    }

    return changed;
}

}  // namespace

std::string_view Settings::UI::name(Scale scale) { return field_of(scale).name; }

std::optional<float> Settings::UI::pixels_a_dp(Scale scale) { return field_of(scale).pixels_a_dp; }

std::string_view Settings::Sound::name(Volume which) { return field_of(which).name; }

int Settings::Sound::held(int volume) {
    const int clamped = std::clamp(volume, 0, FULL_VOLUME);
    return (clamped + (VOLUME_STEP / 2)) / VOLUME_STEP * VOLUME_STEP;
}

int Settings::Sound::volume(Volume which) const { return this->*field_of(which).member; }

int& Settings::Sound::volume(Volume which) { return this->*field_of(which).member; }

Settings Settings::load(const std::filesystem::path& file) {
    // The first run has no file yet.
    if (std::error_code error; !std::filesystem::exists(file, error) && !error) {
        return {};
    }

    const toml::parse_result parsed = toml::parse_file(file.native());
    if (!parsed) {
        const toml::parse_error& error = parsed.error();
        spdlog::warn("settings: {} (line {}, column {}); using the defaults", error.description(),
                     error.source().begin.line, error.source().begin.column);
        return {};
    }

    const toml::table& table = parsed.table();
    // One that is a value is taken as missing, its values each their default.
    for (const std::string_view name : TABLES) {
        if (const toml::node* node = table.get(name); node != nullptr && !node->is_table()) {
            spdlog::warn("settings: {} should be a table; using its defaults", name);
        }
    }

    const Window defaults;
    Settings settings;
    settings.window.width = window_side(table, "window.width", defaults.width);
    settings.window.height = window_side(table, "window.height", defaults.height);
    settings.window.maximized = flag(table, "window.maximized", defaults.maximized);
    settings.window.fullscreen = flag(table, "window.fullscreen", defaults.fullscreen);
    settings.window.vsync = flag(table, "window.vsync", defaults.vsync);
    settings.window.screen = text(table, "window.screen");
    settings.window.screen_id = text(table, "window.screen_id");
    settings.window.backend = backend(table, "window.backend", defaults.backend);
    settings.window.gpu_driver = text(table, "window.gpu_driver");
    settings.window.modern_loading = flag(table, "window.modern_loading", defaults.modern_loading);
    for (const Sound::Volume which : Sound::VOLUMES) {
        settings.sound.volume(which) =
            volume(table, std::format("sound.{}", Sound::name(which)), Sound{}.volume(which));
    }

    settings.sound.in_background = flag(table, "sound.in_background", Sound{}.in_background);

    settings.ui.scale = scale(table, "ui.scale", UI{}.scale);
    settings.game.folder = folder(table, "game.folder");
    settings.player.name = cut_name(text(table, "player.name"));
    settings.hosting.wormnat2 = flag(table, "hosting.wormnat2", Hosting{}.wormnat2);
    const game::MatchLook look;
    settings.match.detail = detail(table, "match.detail", look.detail);
    settings.match.see_through_tags = flag(table, "match.see_through_tags", look.see_through_tags);
    settings.match.replay_info = flag(table, "match.replay_info", look.replay_info);
    settings.match.drop_shadow = flag(table, "match.drop_shadow", look.drop_shadow);
    settings.match.lighting = flag(table, "match.lighting", look.lighting);
    settings.match.particles = flag(table, "match.particles", look.particles);
    settings.match.bloom = flag(table, "match.bloom", look.bloom);
    settings.match.energy_bars = flag(table, "match.energy_bars", look.energy_bars);
    settings.race_delay = race_delay_setting(table, "match.race_delay", MOST_RACE_DELAY);
    settings.controls.bindings = bindings(table);
    return settings;
}

Settings Settings::reset() const {
    Settings fresh;
    fresh.game = game;
    fresh.player = player;
    fresh.hosting = hosting;
    fresh.window.width = window.width;
    fresh.window.height = window.height;
    fresh.window.maximized = window.maximized;
    fresh.window.screen = window.screen;
    fresh.window.screen_id = window.screen_id;
    return fresh;
}

std::expected<void, std::string> Settings::save(const std::filesystem::path& file) const {
    toml::table volumes;
    for (const Sound::Volume which : Sound::VOLUMES) {
        volumes.insert(Sound::name(which), sound.volume(which));
    }

    volumes.insert("in_background", sound.in_background);

    // Strings in double quotes with escapes, every time: a Windows path is full of
    // backslashes, and the formatter would otherwise pick its own kind of string.
    toml::table table{
        {
            "window",
            toml::table{
                {"width", window.width},
                {"height", window.height},
                {"maximized", window.maximized},
                {"fullscreen", window.fullscreen},
                {"vsync", window.vsync},
                {"screen", window.screen},
                {"screen_id", window.screen_id},
                {"backend", backend_name(window.backend)},
                {"gpu_driver", window.gpu_driver},
                {"modern_loading", window.modern_loading},
            },
        },
        {"sound", std::move(volumes)},
        {"ui", toml::table{{"scale", UI::name(ui.scale)}}},
        {
            "game",
            toml::table{{
                "folder",
                utils::utf8_text(game.folder),
            }},
        },
        {"player", toml::table{{"name", player.name}}},
        {"hosting", toml::table{{"wormnat2", hosting.wormnat2}}},
        {
            "match",
            toml::table{
                {"detail", match.detail},
                {"see_through_tags", match.see_through_tags},
                {"replay_info", match.replay_info},
                {"drop_shadow", match.drop_shadow},
                {"lighting", match.lighting},
                {"particles", match.particles},
                {"bloom", match.bloom},
                {"energy_bars", match.energy_bars},
                {"race_delay", race_delay},
            },
        },
    };

    // Only what was changed, which a first run has none of.
    if (toml::table changed = changed_bindings(controls.bindings); !changed.empty()) {
        table.insert("controls", std::move(changed));
    }

    std::ofstream stream(file, std::ios::binary);
    stream << toml::toml_formatter(table, toml::format_flags::allow_unicode_strings) << '\n';
    stream.close();
    if (!stream) {
        return std::unexpected("couldn't write the file");
    }

    return {};
}

}  // namespace wh::app

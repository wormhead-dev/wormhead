// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/sdl/main.hh>

#include <wh/app/app.hh>
#include <wh/app/command_line.hh>
#include <wh/app/game_files.hh>
#include <wh/app/logging.hh>
#include <wh/app/settings.hh>
#include <wh/app/version.hh>
#include <wh/controls/actions/binding_set.hh>
#include <wh/filesystem/game_folder.hh>
#include <wh/game/match/match.hh>
#include <wh/match_setup/game_schemes.hh>
#include <wh/network/endpoint.hh>
#include <wh/network/host_name.hh>
#include <wh/network/name_lookup.hh>
#include <wh/protocol/lan/discovery.hh>
#include <wh/protocol/wormnat/control.hh>
#include <wh/protocol/wormnet/browse.hh>
#include <wh/protocol/wormnet/http.hh>
#include <wh/sdl/app_metadata.hh>
#include <wh/sdl/clock.hh>
#include <wh/sdl/country.hh>
#include <wh/sdl/files/folders.hh>
#include <wh/sdl/log.hh>
#include <wh/sdl/messages.hh>
#include <wh/steam/install_folders.hh>
#include <wh/utils/utf8.hh>
#include <wh/wormnet/game_list.hh>

#include <spdlog/cfg/env.h>
#include <spdlog/spdlog.h>

#include <cstdint>
#include <filesystem>
#include <format>
#include <optional>
#include <print>
#include <string>
#include <utility>

namespace {

constexpr const char* ORGANISATION_NAME = "wormlab";
constexpr const char* USER_FOLDER_NAME = "wormhead";
constexpr const char* SETTINGS_FILE_NAME = "settings.toml";
constexpr const char* APP_NAME = "WORMHEAD";

// Without a log file the app still runs, logging to the console alone.
void start_log_file(const std::filesystem::path& folder) {
    const auto file = wh::app::start_logging(folder);
    if (!file) {
        spdlog::warn("no log file: {}", file.error());
        return;
    }

    spdlog::info("log file {}", wh::utils::utf8_text(*file));
}

void save_settings(const wh::app::Settings& settings, const std::filesystem::path& file) {
    if (const auto saved = settings.save(file); !saved) {
        spdlog::warn("settings not saved to {}: {}", wh::utils::utf8_text(file), saved.error());
        return;
    }

    spdlog::info("settings saved");
}

// A run with no usable folder set opens on the Welcome page, offering the
// one Steam has, when it has one.
wh::app::FirstRun first_run() {
    auto game = wh::app::find_steam_game(wh::steam::install_folders());
    if (!game) {
        spdlog::warn("Steam has no copy of the game");
        return {};
    }

    spdlog::info("found the game in Steam: {}", wh::utils::utf8_text(*game));
    return wh::app::FirstRun{.found = std::move(game)};
}

// Without one the app runs as before, with nothing to play.
void log_game_folder(const std::filesystem::path& folder) {
    if (folder.empty()) {
        spdlog::info("no game folder");
        return;
    }

    spdlog::info("game folder {}", wh::utils::utf8_text(folder));
    if (!wh::app::has_game_files(folder)) {
        spdlog::warn("the game folder has no {}", wh::app::GAME_GRAPHICS);
    }
}

// The match a run starts on: the file given, when it plays. Without one the
// app starts on the menu.
std::optional<wh::game::Match> load_match(const std::optional<std::filesystem::path>& file,
                                          const std::filesystem::path& game_folder,
                                          const wh::controls::BindingSet& bindings) {
    if (!file) {
        return std::nullopt;
    }

    if (game_folder.empty()) {
        spdlog::warn("{} isn't played: there's no game folder", wh::utils::utf8_text(*file));
        return std::nullopt;
    }

    const auto builtins = wh::match_setup::game_builtin_schemes(wh::filesystem::GameFolder(game_folder));
    if (!builtins) {
        spdlog::warn("{} isn't played: {}", wh::utils::utf8_text(*file),
                     wh::app::unread_schemes_text(builtins.error()));
        return std::nullopt;
    }

    auto match = wh::game::Match::load(*file, game_folder, *builtins, bindings);
    if (!match) {
        spdlog::warn("{} isn't played: {}", wh::utils::utf8_text(*file), match.error());
        return std::nullopt;
    }

    return *std::move(match);
}

// The servers a run asks, logged as the run starts: the command line can
// put others in place of WormNET's and WormNAT2's.
void log_servers(const wh::app::CommandLine::Server& wormnet, const wh::app::CommandLine::Server& wormnat) {
    const auto named = [](const wh::app::CommandLine::Server& server, std::uint16_t port) {
        return std::format("{}:{}", server.host, server.port.value_or(port));
    };
    spdlog::info("WormNET {}, WormNAT2 {}", named(wormnet, wh::protocol::wormnet::http::DEFAULT_PORT),
                 named(wormnat, wh::protocol::wormnat::CONTROL_PORT));
}

int fail(const std::string& error) {
    spdlog::error("{}", error);
    wh::sdl::show_error(wh::app::WINDOW_TITLE, error);
    return 1;
}

}  // namespace

int main(int argc, char* argv[]) {
    const std::string version = wh::app::version_text(wh::app::build_version());
    // --version starts nothing, not even the log. A command line that is
    // refused is logged once the log has started.
    const auto command_line = wh::app::CommandLine::parse(argc, argv);
    if (command_line && command_line->version) {
        std::println("wormhead {}", version);
        return 0;
    }

    // Without a user folder the app still runs, but logs to the console alone
    // and starts from the default settings, keeping none.
    const auto folder = wh::sdl::user_folder(ORGANISATION_NAME, USER_FOLDER_NAME);
    if (folder) {
        start_log_file(*folder);
    } else {
        spdlog::warn("no user folder: {}", folder.error());
    }

    spdlog::info("{} {}", APP_NAME, version);
    spdlog::cfg::load_env_levels();
    wh::sdl::forward_logs_to_spdlog();
    // Before SDL starts, which logs them.
    if (const auto named = wh::sdl::set_app_metadata(APP_NAME, version); !named) {
        spdlog::warn("SDL doesn't know the app's version: {}", named.error());
    }

    std::optional<std::filesystem::path> settings_file;
    wh::app::Settings settings;
    if (folder) {
        settings_file = *folder / SETTINGS_FILE_NAME;
        spdlog::info("settings file {}", wh::utils::utf8_text(*settings_file));
        settings = wh::app::Settings::load(*settings_file);
    }

    if (!command_line) {
        return fail(command_line.error());
    }

    // The Welcome page opens when no folder is set, and again when the game
    // has gone from the one that is, as when Steam moves it to another
    // library.
    std::optional<wh::app::FirstRun> first;
    if (!command_line->game_folder && !wh::app::has_game_files(settings.game.folder)) {
        first = first_run();
    }

    // --game-dir is for this run only; the settings keep their own folder.
    const std::filesystem::path game_folder = command_line->game_folder.value_or(settings.game.folder);
    log_game_folder(game_folder);

    // The app's own run is where WormNET's server, the WormNAT2 proxy and the
    // local network's broadcast are named: an app made without them, as a
    // test's, asks none of them. The command line can name other servers.
    // A game hosted takes players at every address of this machine, on
    // WA.exe's port, and one on the local network answers the lists' queries
    // there too, and is announced on the broadcast.
    const auto wormnet = command_line->wormnet.value_or(
        wh::app::CommandLine::Server{.host = std::string(wh::protocol::wormnet::TEAM17_HOST), .port = std::nullopt});
    const auto wormnat = command_line->wormnat.value_or(
        wh::app::CommandLine::Server{.host = std::string(wh::protocol::wormnat::PROXY_HOST), .port = std::nullopt});
    log_servers(wormnet, wormnat);
    wh::wormnet::GameListOptions wormnet_options;
    wormnet_options.host = wormnet.host;
    wormnet_options.port = wormnet.port.value_or(wh::protocol::wormnet::http::DEFAULT_PORT);
    wormnet_options.local_query =
        wh::network::Endpoint{.address = wh::network::BROADCAST, .port = wh::protocol::lan::DISCOVERY_PORT};
    wh::app::HostingOptions hosting{
        .server = wormnet.host,
        .server_port = wormnet_options.port,
        .proxy = wormnat.host,
        .proxy_port = wormnat.port.value_or(wh::protocol::wormnat::CONTROL_PORT),
        // Looked up as WA.exe looks them up as it starts, for a game hosted
        // directly in a WormNET room; nothing waits for the answer.
        .own_addresses = wh::network::NameLookup(wh::network::host_name()),
        .local_answer_at = {.address = wh::network::ANY_ADDRESS, .port = wh::protocol::lan::DISCOVERY_PORT},
        .local_announce_at =
            wh::network::Endpoint{.address = wh::network::BROADCAST, .port = wh::protocol::lan::DISCOVERY_PORT},
        .game_at = {.address = wh::network::ANY_ADDRESS, .port = wh::protocol::lan::DEFAULT_GAME_PORT},
        .country = wh::sdl::preferred_country()};
    auto app = wh::app::App::create({.settings = settings,
                                     .game_folder = game_folder,
                                     .match = load_match(command_line->replay, game_folder, settings.controls.bindings),
                                     .first_run = first,
                                     .wormnet = std::move(wormnet_options),
                                     .hosting = std::move(hosting),
                                     .update_url =
                                         "https://api.github.com/repos/wormhead-dev/wormhead/releases/latest"});
    if (!app) {
        return fail(app.error());
    }

    while (app->running()) {
        app->handle_events();
        if (app->take_settings_changed() && settings_file) {
            save_settings(app->settings(), *settings_file);
        }

        app->advance(wh::sdl::ticks());
        if (auto drawn = app->draw(); !drawn) {
            return fail(drawn.error());
        }

        if (const auto next = app->next_frame_ns(wh::sdl::ticks_ns())) {
            wh::sdl::sleep_until_ns(*next);
        }
    }

    if (settings_file) {
        save_settings(app->settings(), *settings_file);
    }

    if (const auto& failure = app->failure()) {
        return fail(*failure);
    }

    spdlog::info("stopped");
    return 0;
}

// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/sdl/screens/screens.hh>

#include <screens/screen_ids.hh>
#include <screens/screen_names.hh>
#include <window/window_place.hh>

#include <wh/sdl/messages.hh>
#include <wh/sdl/screens/saved_screen.hh>

#include <SDL3/SDL_stdinc.h>
#include <SDL3/SDL_video.h>

#include <algorithm>
#include <cstddef>
#include <format>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace wh::sdl {

namespace {

struct FreeDisplays {
    void operator()(SDL_DisplayID* displays) const { SDL_free(displays); }
};

// The screens SDL lists now, with their names made distinct and the ids
// their monitors keep from one run to the next.
struct Screens {
    std::vector<SDL_DisplayID> ids;
    std::vector<std::string> names;
    std::vector<std::string> kept_ids;
};

Screens screens() {
    int count = 0;
    const std::unique_ptr<SDL_DisplayID, FreeDisplays> listed(SDL_GetDisplays(&count));
    if (!listed) {
        return {};
    }

    Screens found;
    std::vector<std::string> own_names;
    for (const SDL_DisplayID id : std::span(listed.get(), static_cast<std::size_t>(std::max(count, 0)))) {
        const char* name = SDL_GetDisplayName(id);
        found.ids.push_back(id);
        own_names.emplace_back(name == nullptr ? "" : name);
        found.kept_ids.push_back(screen_id(id));
    }

    found.names = distinct_screen_names(own_names);
    return found;
}

// A maximized window doesn't move: it moves restored, and is maximized again
// after, on the screen it moved to or where it was.
std::expected<void, std::string> move_windowed(SDL_Window* moving, SDL_DisplayID screen) {
    const bool maximized = (SDL_GetWindowFlags(moving) & SDL_WINDOW_MAXIMIZED) != 0;
    if (maximized) {
        if (!SDL_RestoreWindow(moving)) {
            return std::unexpected(last_error());
        }

        SDL_SyncWindow(moving);
    }

    auto placed = place_on_screen(moving, screen);
    if (maximized && !SDL_MaximizeWindow(moving) && placed) {
        return std::unexpected(last_error());
    }

    return placed;
}

}  // namespace

std::vector<std::string> distinct_screen_names(std::span<const std::string> names) {
    std::vector<std::string> distinct;
    distinct.reserve(names.size());
    for (std::size_t place = 0; place < names.size(); ++place) {
        const std::string own = names[place].empty() ? std::format("Screen {}", place + 1) : names[place];
        // Numbered on past any name taken already, made up or a screen's own.
        std::string name = own;
        for (int number = 2; std::ranges::contains(distinct, name); ++number) {
            name = std::format("{} ({})", own, number);
        }

        distinct.push_back(std::move(name));
    }

    return distinct;
}

std::optional<std::size_t> saved_screen_place(std::span<const std::string> ids, std::span<const std::string> names,
                                              const SavedScreen& saved) {
    const auto place_of = [](std::span<const std::string> listed, const std::string& wanted) {
        const auto found = std::ranges::find(listed, wanted);
        return wanted.empty() || found == listed.end()
                   ? std::nullopt
                   : std::optional(static_cast<std::size_t>(found - listed.begin()));
    };
    if (const std::optional<std::size_t> place = place_of(ids, saved.id)) {
        return place;
    }

    return place_of(names, saved.name);
}

SDL_DisplayID screen_named(std::string_view name) {
    const Screens found = screens();
    const auto place = std::ranges::find(found.names, name);
    return place == found.names.end() ? 0 : found.ids.at(static_cast<std::size_t>(place - found.names.begin()));
}

SDL_DisplayID screen_saved(const SavedScreen& saved) {
    const Screens found = screens();
    const std::optional<std::size_t> place = saved_screen_place(found.kept_ids, found.names, saved);
    return place ? found.ids.at(*place) : 0;
}

std::vector<std::string> screen_names() { return screens().names; }

SavedScreen window_screen(const Window& window) {
    const SDL_DisplayID on = SDL_GetDisplayForWindow(window.get());
    const Screens found = screens();
    const auto place = std::ranges::find(found.ids, on);
    if (on == 0 || place == found.ids.end()) {
        return {};
    }

    const auto at = static_cast<std::size_t>(place - found.ids.begin());
    return {.name = found.names.at(at), .id = found.kept_ids.at(at)};
}

std::expected<SavedScreen, std::string> move_to_screen(const Window& window, std::string_view name) {
    const Screens found = screens();
    const auto place = std::ranges::find(found.names, name);
    if (place == found.names.end()) {
        return std::unexpected(std::format("no screen is named {}", name));
    }

    const auto at = static_cast<std::size_t>(place - found.names.begin());
    const SDL_DisplayID screen = found.ids.at(at);

    SDL_Window* const moving = window.get();
    // A fullscreen window moves out of fullscreen, and fills the screen after:
    // moved in fullscreen, a window maximized under it was restored later
    // across two screens on Windows.
    const bool fullscreen = (SDL_GetWindowFlags(moving) & SDL_WINDOW_FULLSCREEN) != 0;
    if (fullscreen) {
        if (!SDL_SetWindowFullscreen(moving, false)) {
            return std::unexpected(last_error());
        }

        SDL_SyncWindow(moving);
    }

    auto moved = move_windowed(moving, screen);
    if (fullscreen) {
        if (!SDL_SetWindowFullscreen(moving, true) && moved) {
            return std::unexpected(last_error());
        }

        SDL_SyncWindow(moving);
    }

    if (!moved) {
        return std::unexpected(std::move(moved.error()));
    }

    return SavedScreen{.name = found.names.at(at), .id = found.kept_ids.at(at)};
}

}  // namespace wh::sdl

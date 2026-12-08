// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <wh/sdl/screens/saved_screen.hh>

#include <SDL3/SDL_video.h>

#include <cstddef>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace wh::sdl {

// `names` each made its own, in their order: a name as it is the first time,
// and with " (2)", " (3)" and so on after it each time it comes again, past
// any number a name before it holds already. An empty name is "Screen" and
// its place in the list from 1. Two screens of the same name are told apart
// by the order the system lists them in, which may change from one start
// of it to the next.
[[nodiscard]] std::vector<std::string> distinct_screen_names(std::span<const std::string> names);

// Of the screens with `ids` and distinct `names`, in the order the system
// lists them, the place of the one `saved` is: the one of its id, else the
// one of its name, which may be another monitor of the same name when its
// own is gone; none when no screen has either. An empty id or name is none.
[[nodiscard]] std::optional<std::size_t> saved_screen_place(std::span<const std::string> ids,
                                                            std::span<const std::string> names,
                                                            const SavedScreen& saved);

// The screen connected now that `name` names, as screen_names gives it; 0,
// SDL's id of no screen, when none does.
[[nodiscard]] SDL_DisplayID screen_named(std::string_view name);

// The screen connected now that `saved` is (saved_screen_place); 0 when
// none is.
[[nodiscard]] SDL_DisplayID screen_saved(const SavedScreen& saved);

}  // namespace wh::sdl

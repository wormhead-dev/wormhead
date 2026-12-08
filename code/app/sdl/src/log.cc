// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/sdl/log.hh>

#include <SDL3/SDL_log.h>

#include <spdlog/spdlog.h>

namespace wh::sdl {

namespace {

spdlog::level::level_enum level_of(SDL_LogPriority priority) {
    switch (priority) {
    case SDL_LOG_PRIORITY_TRACE:
        return spdlog::level::trace;
    case SDL_LOG_PRIORITY_VERBOSE:
    case SDL_LOG_PRIORITY_DEBUG:
        return spdlog::level::debug;
    case SDL_LOG_PRIORITY_WARN:
        return spdlog::level::warn;
    case SDL_LOG_PRIORITY_ERROR:
        return spdlog::level::err;
    case SDL_LOG_PRIORITY_CRITICAL:
        return spdlog::level::critical;
    default:
        return spdlog::level::info;
    }
}

void SDLCALL forward(void* /*userdata*/, int /*category*/, SDL_LogPriority priority, const char* message) {
    spdlog::log(level_of(priority), "SDL: {}", message);
}

}  // namespace

void forward_logs_to_spdlog() {
    SDL_SetLogPriorities(SDL_LOG_PRIORITY_TRACE);
    SDL_SetLogOutputFunction(forward, nullptr);
}

}  // namespace wh::sdl

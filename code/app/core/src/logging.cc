// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/app/logging.hh>

#include <wh/utils/utf8.hh>

#include <spdlog/common.h>
#include <spdlog/logger.h>
#include <spdlog/sinks/rotating_file_sink.h>
#include <spdlog/sinks/stdout_color_sinks.h>
#include <spdlog/spdlog.h>

#include <array>
#include <cstddef>
#include <format>
#include <memory>
#include <system_error>

namespace wh::app {

namespace {

constexpr const char* LOG_FILE_NAME = "wormhead.log";
// The runs before, the newest first.
constexpr std::array<const char*, 2> EARLIER_LOG_FILE_NAMES{"wormhead.1.log", "wormhead.2.log"};
// Where the last run's log waits while the earlier ones move up.
constexpr const char* MOVING_LOG_FILE_NAME = "wormhead.log.moving";
constexpr std::size_t MAX_LOG_FILE_BYTES = std::size_t{5} * 1024 * 1024;
// The sink's own rotation at MAX_LOG_FILE_BYTES keeps as many.
constexpr std::size_t KEPT_EARLIER_FILES = EARLIER_LOG_FILE_NAMES.size();
constexpr bool NEW_FILE_EACH_RUN = false;

std::unexpected<std::string> refusal(const std::filesystem::path& file, const std::error_code& error) {
    return std::unexpected(std::format("{}: {}", utils::utf8_text(file), error.message()));
}

// A move after the last run's log went out failed: that log goes back where
// the next run looks for it.
std::unexpected<std::string> put_back(const std::filesystem::path& moving, const std::filesystem::path& latest,
                                      const std::filesystem::path& file, const std::error_code& error) {
    std::error_code ignored;
    std::filesystem::rename(moving, latest, ignored);
    return refusal(file, error);
}

// The last run's log becomes wormhead.1.log, that one wormhead.2.log, and the
// oldest goes. The last run's log moves out first: a log another run still
// writes can't be moved on Windows, and then nothing is touched. spdlog's own
// rotation would empty that file before giving up.
std::expected<void, std::string> move_earlier_runs(const std::filesystem::path& folder) {
    const std::filesystem::path latest = folder / LOG_FILE_NAME;
    std::error_code error;
    if (!std::filesystem::exists(latest, error) || std::filesystem::file_size(latest, error) == 0) {
        return {};
    }

    const std::filesystem::path moving = folder / MOVING_LOG_FILE_NAME;
    std::filesystem::rename(latest, moving, error);
    if (error) {
        return refusal(latest, error);
    }

    for (std::size_t index = EARLIER_LOG_FILE_NAMES.size() - 1; index > 0; --index) {
        const std::filesystem::path older = folder / EARLIER_LOG_FILE_NAMES.at(index - 1);
        if (!std::filesystem::exists(older, error)) {
            continue;
        }

        std::filesystem::rename(older, folder / EARLIER_LOG_FILE_NAMES.at(index), error);
        if (error) {
            return put_back(moving, latest, older, error);
        }
    }

    std::filesystem::rename(moving, folder / EARLIER_LOG_FILE_NAMES.front(), error);
    if (error) {
        return put_back(moving, latest, moving, error);
    }

    return {};
}

}  // namespace

std::expected<std::filesystem::path, std::string> start_logging(const std::filesystem::path& folder) {
    if (const auto moved = move_earlier_runs(folder); !moved) {
        return std::unexpected(moved.error());
    }

    std::filesystem::path file = folder / LOG_FILE_NAME;
    std::shared_ptr<spdlog::sinks::rotating_file_sink_mt> file_sink;
    try {
        file_sink = std::make_shared<spdlog::sinks::rotating_file_sink_mt>(file.native(), MAX_LOG_FILE_BYTES,
                                                                           KEPT_EARLIER_FILES, NEW_FILE_EACH_RUN);
    } catch (const spdlog::spdlog_ex& error) {
        return std::unexpected(error.what());
    }

    auto logger = std::make_shared<spdlog::logger>(
        "", spdlog::sinks_init_list{std::make_shared<spdlog::sinks::stdout_color_sink_mt>(), file_sink});
    // A crash keeps every line written before it.
    logger->flush_on(spdlog::level::trace);
    spdlog::set_default_logger(logger);
    return file;
}

}  // namespace wh::app

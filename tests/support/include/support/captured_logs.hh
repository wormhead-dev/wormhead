// SPDX-License-Identifier: GPL-3.0-or-later
// spdlog's messages as a test sees them. spdlog's default logger is
// process-wide, so the capture puts it back as it goes, and the other tests
// log as before. Header only, for the tests that link spdlog.
#pragma once

#include <spdlog/common.h>
#include <spdlog/details/log_msg.h>
#include <spdlog/logger.h>
#include <spdlog/sinks/callback_sink.h>
#include <spdlog/spdlog.h>

#include <algorithm>
#include <iterator>
#include <memory>
#include <string>
#include <vector>

namespace wh::testing {

struct Logged {
    spdlog::level::level_enum level;
    std::string text;

    bool operator==(const Logged&) const = default;
};

// Every message logged while it lives, at every level, in order.
class CapturedLogs {
public:
    CapturedLogs() {
        auto sink = std::make_shared<spdlog::sinks::callback_sink_mt>([this](const spdlog::details::log_msg& message) {
            logged_.push_back(
                {.level = message.level, .text = std::string(message.payload.data(), message.payload.size())});
        });
        auto logger = std::make_shared<spdlog::logger>("captured", sink);
        logger->set_level(spdlog::level::trace);
        spdlog::set_default_logger(logger);
    }

    CapturedLogs(const CapturedLogs&) = delete;
    CapturedLogs& operator=(const CapturedLogs&) = delete;
    CapturedLogs(CapturedLogs&&) = delete;
    CapturedLogs& operator=(CapturedLogs&&) = delete;

    ~CapturedLogs() { spdlog::set_default_logger(previous_); }

    [[nodiscard]] const std::vector<Logged>& logged() const { return logged_; }

    // What was logged as a warning or worse.
    [[nodiscard]] std::vector<Logged> warnings() const {
        std::vector<Logged> warned;
        std::ranges::copy_if(logged_, std::back_inserter(warned),
                             [](const Logged& entry) { return entry.level >= spdlog::level::warn; });
        return warned;
    }

private:
    std::shared_ptr<spdlog::logger> previous_ = spdlog::default_logger();
    std::vector<Logged> logged_;
};

}  // namespace wh::testing

// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/app/logging.hh>
#include <wh/utils/utf8.hh>

#include <support/temp_folder.hh>

#include <catch2/catch_test_macros.hpp>

#include <spdlog/logger.h>
#include <spdlog/spdlog.h>

#include <filesystem>
#include <fstream>
#include <iterator>
#include <memory>
#include <string>

using wh::app::start_logging;
using wh::testing::TempFolder;

namespace {

// start_logging replaces spdlog's process-wide default logger. Putting the
// old one back also closes the log file, as the end of a run would, so the
// next run can move it and the folder can be removed.
class DefaultLoggerKept {
public:
    DefaultLoggerKept() = default;
    DefaultLoggerKept(const DefaultLoggerKept&) = delete;
    DefaultLoggerKept& operator=(const DefaultLoggerKept&) = delete;
    DefaultLoggerKept(DefaultLoggerKept&&) = delete;
    DefaultLoggerKept& operator=(DefaultLoggerKept&&) = delete;

    ~DefaultLoggerKept() { spdlog::set_default_logger(previous_); }

    [[nodiscard]] const std::shared_ptr<spdlog::logger>& previous() const { return previous_; }

private:
    std::shared_ptr<spdlog::logger> previous_ = spdlog::default_logger();
};

std::string contents(const std::filesystem::path& file) {
    std::ifstream stream(file, std::ios::binary);
    return {std::istreambuf_iterator<char>(stream), std::istreambuf_iterator<char>()};
}

}  // namespace

TEST_CASE("a run logs to wormhead.log, and the next moves it to wormhead.1.log", "[app]") {
    const TempFolder temp("wh-app-core-tests");
    const std::filesystem::path log = temp.root() / "wormhead.log";
    {
        const DefaultLoggerKept first_run;
        CHECK(start_logging(temp.root()).value() == log);
        spdlog::info("the first run");
    }

    CHECK(contents(log).contains("the first run"));
    {
        const DefaultLoggerKept second_run;
        CHECK(start_logging(temp.root()).value() == log);
        spdlog::info("the second run");
    }

    const std::string latest = contents(log);
    CHECK(latest.contains("the second run"));
    CHECK_FALSE(latest.contains("the first run"));
    CHECK(contents(temp.root() / "wormhead.1.log").contains("the first run"));
}

TEST_CASE("the two runs before are kept, and the one before them goes", "[app]") {
    const TempFolder temp("wh-app-core-tests");
    for (const char* run : {"run A", "run B", "run C", "run D"}) {
        const DefaultLoggerKept kept;
        REQUIRE(start_logging(temp.root()).has_value());
        spdlog::info(run);
    }

    CHECK(contents(temp.root() / "wormhead.log").contains("run D"));
    CHECK(contents(temp.root() / "wormhead.1.log").contains("run C"));
    CHECK(contents(temp.root() / "wormhead.2.log").contains("run B"));
    for (const auto& entry : std::filesystem::directory_iterator(temp.root())) {
        CHECK_FALSE(contents(entry.path()).contains("run A"));
    }
}

TEST_CASE("a run that logged nothing is no run kept", "[app]") {
    const TempFolder temp("wh-app-core-tests");
    {
        const DefaultLoggerKept kept;
        REQUIRE(start_logging(temp.root()).has_value());
        spdlog::info("the run with lines");
    }

    for (int run = 0; run < 2; ++run) {
        const DefaultLoggerKept kept;
        REQUIRE(start_logging(temp.root()).has_value());
    }

    CHECK(contents(temp.root() / "wormhead.log").empty());
    CHECK(contents(temp.root() / "wormhead.1.log").contains("the run with lines"));
    CHECK_FALSE(std::filesystem::exists(temp.root() / "wormhead.2.log"));
}

// Another run of the app, still writing its log. Windows won't move a file
// that another process has open; elsewhere it moves, and the other run writes
// on in it.
TEST_CASE("a log another run still writes keeps its lines", "[app]") {
    const TempFolder temp("wh-app-core-tests");
    const std::filesystem::path log = temp.root() / "wormhead.log";
    std::ofstream other_run(log, std::ios::binary);
    other_run << "the other run\n" << std::flush;

    const DefaultLoggerKept kept;
    const auto started = start_logging(temp.root());
#if defined(_WIN32)
    REQUIRE_FALSE(started.has_value());
    CHECK(started.error().starts_with(wh::utils::utf8_text(log) + ":"));
    CHECK(contents(log) == "the other run\n");
    CHECK(spdlog::default_logger() == kept.previous());
#else
    REQUIRE(started.has_value());
    spdlog::info("this run");
    CHECK(contents(temp.root() / "wormhead.1.log") == "the other run\n");
    CHECK(contents(log).contains("this run"));
#endif
}

// A folder where a log would go stands in for a file that won't move, on
// every system.
TEST_CASE("a last run's log that can't move out is left with the runs before it", "[app]") {
    const TempFolder temp("wh-app-core-tests");
    for (const char* run : {"the run before last", "the last run"}) {
        const DefaultLoggerKept kept;
        REQUIRE(start_logging(temp.root()).has_value());
        spdlog::info(run);
    }

    const std::filesystem::path blocked = temp.root() / "wormhead.log.moving";
    std::filesystem::create_directory(blocked);
    std::ofstream(blocked / "in the way").put('x');

    const DefaultLoggerKept kept;
    const std::filesystem::path log = temp.root() / "wormhead.log";
    const auto started = start_logging(temp.root());
    REQUIRE_FALSE(started.has_value());
    CHECK(started.error().starts_with(wh::utils::utf8_text(log) + ":"));
    CHECK(contents(log).contains("the last run"));
    CHECK(contents(temp.root() / "wormhead.1.log").contains("the run before last"));
    CHECK(spdlog::default_logger() == kept.previous());
}

TEST_CASE("a log of the runs before that can't move up puts the last run's log back", "[app]") {
    const TempFolder temp("wh-app-core-tests");
    for (const char* run : {"the run before last", "the last run"}) {
        const DefaultLoggerKept kept;
        REQUIRE(start_logging(temp.root()).has_value());
        spdlog::info(run);
    }

    const std::filesystem::path blocked = temp.root() / "wormhead.2.log";
    std::filesystem::create_directory(blocked);
    std::ofstream(blocked / "in the way").put('x');

    const DefaultLoggerKept kept;
    const auto started = start_logging(temp.root());
    REQUIRE_FALSE(started.has_value());
    CHECK(started.error().starts_with(wh::utils::utf8_text(temp.root() / "wormhead.1.log") + ":"));
    CHECK(contents(temp.root() / "wormhead.log").contains("the last run"));
    CHECK(contents(temp.root() / "wormhead.1.log").contains("the run before last"));
    CHECK_FALSE(std::filesystem::exists(temp.root() / "wormhead.log.moving"));
    CHECK(spdlog::default_logger() == kept.previous());
}

TEST_CASE("a log file that can't be opened leaves the console logging", "[app]") {
    const TempFolder temp("wh-app-core-tests");
    const std::filesystem::path not_a_folder = temp.root() / "not-a-folder";
    std::ofstream(not_a_folder).put('x');

    const DefaultLoggerKept kept;
    CHECK_FALSE(start_logging(not_a_folder).has_value());
    CHECK(spdlog::default_logger() == kept.previous());
}

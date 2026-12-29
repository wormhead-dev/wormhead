// SPDX-License-Identifier: GPL-3.0-or-later
// The check on its thread: started, followed each frame, and stopped.
#include <wh/update/update_check.hh>

#include <support/release_server.hh>
#include <support/waiting.hh>

#include <catch2/catch_test_macros.hpp>

#include <chrono>
#include <memory>
#include <optional>
#include <string>

using wh::test::release_answer;
using wh::test::ReleaseServer;
using wh::update::ReleaseAnswer;
using wh::update::UpdateCheck;

namespace {

// The answer of `check`, followed as the app's frames follow it while
// `server` answers.
ReleaseAnswer followed(UpdateCheck& check, ReleaseServer& server) {
    std::optional<ReleaseAnswer> answer;
    REQUIRE(wh::test::until([&] {
        server.update();
        answer = check.follow();
        return answer.has_value();
    }));
    return answer.value();
}

}  // namespace

TEST_CASE("a started release check gives its answer once", "[update]") {
    ReleaseServer server;
    server.answer(release_answer("v0.3.0"));

    UpdateCheck check;
    CHECK_FALSE(check.follow());
    check.start(server.url(), "0.2.0");
    CHECK(followed(check, server) == ReleaseAnswer(std::optional<std::string>("0.3.0")));
    CHECK_FALSE(check.follow());
}

TEST_CASE("a release check with no URL asks nobody", "[update]") {
    UpdateCheck check;
    check.start("", "0.2.0");
    CHECK_FALSE(check.follow());
}

TEST_CASE("starting a release check again stops the one that runs", "[update]") {
    ReleaseServer stalled;
    ReleaseServer server;
    server.answer(release_answer("v0.3.0"));

    UpdateCheck check;
    check.start(stalled.url(), "0.2.0");
    REQUIRE(wh::test::until([&] {
        stalled.update();
        return stalled.waiting() == 1;
    }));
    check.start(server.url(), "0.2.0");
    CHECK(followed(check, server) == ReleaseAnswer(std::optional<std::string>("0.3.0")));
    // The first check's connection went with it.
    REQUIRE(wh::test::until([&] {
        stalled.update();
        return stalled.waiting() == 0;
    }));
}

TEST_CASE("destroying a release check stops a stalled read at once", "[update]") {
    ReleaseServer server;
    auto check = std::make_unique<UpdateCheck>();
    check->start(server.url(), "0.2.0");
    REQUIRE(wh::test::until([&] {
        server.update();
        return server.waiting() == 1;
    }));

    // Far short of the check's time limit of six seconds: the stop is seen
    // within a few milliseconds.
    const auto before = std::chrono::steady_clock::now();
    check.reset();
    CHECK(std::chrono::steady_clock::now() - before < std::chrono::seconds(1));
    REQUIRE(wh::test::until([&] {
        server.update();
        return server.waiting() == 0;
    }));
}

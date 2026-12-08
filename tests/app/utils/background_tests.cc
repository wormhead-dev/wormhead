// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/utils/background.hh>

#include <catch2/catch_test_macros.hpp>

#include <atomic>
#include <chrono>
#include <latch>
#include <stdexcept>
#include <string>
#include <thread>

using wh::utils::Background;

TEST_CASE("background work is done on its own thread, and its result taken once it is", "[utils]") {
    std::latch go(1);
    Background<std::string> work([&go] {
        go.wait();
        return std::string("map");
    });

    // It waits for the test, so it can't be done yet.
    CHECK_FALSE(work.done());
    go.count_down();
    CHECK(work.take() == "map");
    CHECK(work.done());
}

TEST_CASE("background work destroyed before it is done is waited for", "[utils]") {
    std::latch go(1);
    std::atomic<bool> ran = false;
    // Lets the work go on a while after the scope ends.
    std::jthread late([&go] {
        std::this_thread::sleep_for(std::chrono::milliseconds(50));
        go.count_down();
    });
    {
        const Background<int> work([&go, &ran] {
            go.wait();
            ran = true;
            return 1;
        });
    }

    CHECK(ran);
}

TEST_CASE("background work that throws is done, and its result throws what it threw", "[utils]") {
    Background<int> work([]() -> int { throw std::runtime_error("no map"); });
    while (!work.done()) {
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }

    CHECK_THROWS_AS(work.take(), std::runtime_error);
}

// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/controls/actions/context.hh>

#include <catch2/catch_test_macros.hpp>

#include <cstddef>

using namespace wh::controls;

TEST_CASE("every context's name names it back") {
    for (std::size_t index = 0; index < CONTEXT_COUNT; ++index) {
        const auto context = static_cast<Context>(index);
        CHECK(context_named(context_name(context)) == context);
    }

    CHECK(context_name(Context::MATCH) == "match");
    CHECK(context_name(Context::MENU) == "menu");
    CHECK(context_name(Context::POINTER) == "pointer");
}

TEST_CASE("a name no context has names nothing") {
    CHECK_FALSE(context_named("").has_value());
    CHECK_FALSE(context_named("Match").has_value());
    CHECK_FALSE(context_named("lobby").has_value());
}

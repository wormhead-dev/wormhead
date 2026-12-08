// SPDX-License-Identifier: GPL-3.0-or-later
#include <online/game_schemes.hh>
#include <online/lobby_start.hh>

#include <wh/assets/maps/map.hh>
#include <wh/protocol/lobby/client.hh>
#include <wh/protocol/lobby/host.hh>
#include <wh/protocol/lobby/messages.hh>

#include <support/builtin_schemes_program.hh>

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string_view>

using wh::app::GameSchemes;
using wh::app::hosted_library_map;
using wh::app::INTERMEDIATE_SCHEME;
using wh::app::lobby_start;

namespace lobby = wh::protocol::lobby;

namespace {

// A source that has no built-in schemes.
class NoBuiltins final : public lobby::SchemeSource {
public:
    [[nodiscard]] std::optional<lobby::SchemeBody> builtin(std::int32_t /*index*/) const override {
        return std::nullopt;
    }

    [[nodiscard]] std::array<std::uint8_t, lobby::SCHEME_EXTENDED_SIZE> default_extended() const override { return {}; }

    [[nodiscard]] bool extended_valid(const lobby::SchemeBody& /*body*/) const override { return true; }
};

// The map library's map a lobby starts on.
lobby::MapBytes named_of(const lobby::HostOptions& start) {
    REQUIRE(start.map.named.has_value());
    return start.map.named.value_or(lobby::MapBytes{});
}

std::size_t landscape_named(std::string_view name) {
    const auto landscapes = wh::assets::image_landscapes();
    const auto found = std::ranges::find(landscapes, name, &wh::assets::ImageLandscape::name);
    REQUIRE(found != landscapes.end());
    return static_cast<std::size_t>(found - landscapes.begin());
}

}  // namespace

TEST_CASE("a lobby starts on the built-in Intermediate", "[app]") {
    const GameSchemes schemes(wh::assets::test::made_builtin_schemes());
    const lobby::HostOptions start = lobby_start(schemes, 0);
    CHECK(start.scheme.builtin == INTERMEDIATE_SCHEME);
    CHECK(start.scheme.body == schemes.builtin(INTERMEDIATE_SCHEME));
    CHECK_FALSE(start.scheme.modified);
}

TEST_CASE("a lobby whose schemes have no Intermediate starts on no built-in", "[app]") {
    const NoBuiltins schemes;
    const lobby::HostOptions start = lobby_start(schemes, 0);
    CHECK(start.scheme.builtin == -1);
    CHECK(start.scheme.body == lobby::SchemeBody{});
}

TEST_CASE("a lobby starts on the image landscape its pick names, counted round the list", "[app]") {
    const GameSchemes schemes;
    const auto landscapes = wh::assets::image_landscapes();
    const std::uint32_t pick = GENERATE(0U, 7U, 51U, 52U, 100U);
    CAPTURE(pick);

    const lobby::HostOptions start = lobby_start(schemes, pick);
    CHECK(lobby::map_text(named_of(start)) == landscapes[pick % landscapes.size()].name);
    CHECK(start.map.file.empty());
    CHECK(start.map.oldest_version == -7);
}

TEST_CASE("a lobby's image landscape is sent as a cavern only when its name is one", "[app]") {
    const GameSchemes schemes;
    const std::string_view name =
        GENERATE(std::string_view{"Horny"}, std::string_view{"Junk"}, std::string_view{"Tech"});
    CAPTURE(name);

    const lobby::MapBytes cavern = named_of(lobby_start(schemes, static_cast<std::uint32_t>(landscape_named(name))));
    CHECK(lobby::map_text(cavern) == name);
    CHECK(cavern.back() == 1);

    CHECK(named_of(lobby_start(schemes, 0)).back() == 0);
}

TEST_CASE("a map of the library goes by its name to every version, a cavern by its name", "[app]") {
    const lobby::HostedMap tech = hosted_library_map("Tech");
    REQUIRE(tech.named.has_value());
    CHECK(lobby::map_text(tech.named.value_or(lobby::MapBytes{})) == "Tech");
    CHECK(tech.named.value_or(lobby::MapBytes{}).back() == 1);
    CHECK(tech.file.empty());
    CHECK(tech.fallback.empty());
    // WA.exe gives -7 for a named map.
    CHECK(tech.oldest_version == -7);

    CHECK(hosted_library_map("Bridge").named.value_or(lobby::MapBytes{}).back() == 0);
}

// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <wh/assets/game_files/builtin_schemes.hh>
#include <wh/protocol/lobby/client.hh>

#include <array>
#include <cstdint>
#include <optional>

namespace wh::app {

// The schemes a lobby takes from the game, as WA.exe has them: its built-in
// schemes, read from the player's WA.exe, and its extended options' defaults
// and ranges.
class GameSchemes final : public protocol::lobby::SchemeSource {
public:
    // No built-ins until use() gives them.
    GameSchemes() = default;

    explicit GameSchemes(const assets::BuiltinSchemes& builtins) : builtins_(builtins) {}

    // The built-ins are `builtins`, the game's, as the app read them.
    void use(const assets::BuiltinSchemes& builtins) { builtins_ = builtins; }

    // None for a number that is no built-in, or while the game's built-ins
    // are not read.
    [[nodiscard]] std::optional<protocol::lobby::SchemeBody> builtin(std::int32_t index) const override;
    [[nodiscard]] std::array<std::uint8_t, protocol::lobby::SCHEME_EXTENDED_SIZE> default_extended() const override;
    [[nodiscard]] bool extended_valid(const protocol::lobby::SchemeBody& body) const override;

private:
    std::optional<assets::BuiltinSchemes> builtins_;
};

}  // namespace wh::app

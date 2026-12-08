// SPDX-License-Identifier: GPL-3.0-or-later
#include <online/game_schemes.hh>

#include <wh/assets/game_files/scheme.hh>

#include <algorithm>
#include <array>
#include <cstdint>
#include <optional>
#include <span>

namespace wh::app {

namespace lobby = protocol::lobby;

static_assert(lobby::SCHEME_BODY_SIZE == assets::SCHEME_BODY_SIZE);
static_assert(lobby::SCHEME_EXTENDED_OFFSET == assets::SCHEME_EXTENDED_OFFSET);
static_assert(lobby::SCHEME_EXTENDED_SIZE == assets::SCHEME_EXTENDED_SIZE);

std::optional<lobby::SchemeBody> GameSchemes::builtin(std::int32_t index) const {
    const auto schemes = assets::builtin_schemes();
    if (!builtins_ || std::ranges::find(schemes, index, &assets::BuiltinScheme::index) == schemes.end()) {
        return std::nullopt;
    }

    return builtins_->load(index).bytes;
}

std::array<std::uint8_t, lobby::SCHEME_EXTENDED_SIZE> GameSchemes::default_extended() const {
    std::array<std::uint8_t, lobby::SCHEME_EXTENDED_SIZE> options{};
    std::ranges::copy(assets::default_extended_options(), options.begin());
    return options;
}

bool GameSchemes::extended_valid(const lobby::SchemeBody& body) const {
    const std::span<const std::uint8_t, lobby::SCHEME_EXTENDED_SIZE> extended(
        body.begin() + lobby::SCHEME_EXTENDED_OFFSET, lobby::SCHEME_EXTENDED_SIZE);
    return !assets::first_invalid_extended_option(extended).has_value();
}

}  // namespace wh::app

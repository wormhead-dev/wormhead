// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/protocol/lobby/chat_box.hh>

#include <algorithm>
#include <cctype>
#include <format>
#include <optional>
#include <string>
#include <string_view>
#include <utility>

namespace wh::protocol::lobby {

namespace {

constexpr char COMMAND = '/';
constexpr char SPACE = ' ';

// A text and what follows its first space, or all of it and nothing.
std::pair<std::string_view, std::string_view> split(std::string_view text) {
    const std::size_t space = text.find(SPACE);
    if (space == std::string_view::npos) {
        return {text, {}};
    }

    return {text.substr(0, space), text.substr(space + 1)};
}

// As _mbsicmp compares a command with the box's: ASCII letters in any case.
bool named(std::string_view command, std::string_view name) {
    return std::ranges::equal(command, name, [](char typed, char letter) {
        return std::tolower(static_cast<unsigned char>(typed)) == static_cast<unsigned char>(letter);
    });
}

}  // namespace

std::optional<std::string> chat_box_line(std::string_view typed, std::string_view nick) {
    if (typed.empty()) {
        return std::nullopt;
    }

    if (!typed.starts_with(COMMAND)) {
        return std::format("GLB:{}:ALL:{}", nick, typed);
    }

    const auto [command, rest] = split(typed.substr(1));
    if (named(command, "me")) {
        if (rest.empty()) {
            return std::nullopt;
        }

        return std::format("SYS:{}:ALL:{} {}", nick, nick, rest);
    }

    if (named(command, "msg")) {
        const std::size_t space = rest.find(SPACE);
        if (space == std::string_view::npos || space + 1 == rest.size()) {
            return std::nullopt;
        }

        const std::string_view to = rest.substr(0, std::min(space, CHAT_TARGET_LENGTH));
        return std::format("PRV:{}:{}:{}", nick, to, rest.substr(space + 1));
    }

    return std::nullopt;
}

bool away_command(std::string_view typed) {
    if (!typed.starts_with(COMMAND)) {
        return false;
    }

    const std::string_view command = split(typed.substr(1)).first;
    return named(command, "afk") || named(command, "away");
}

}  // namespace wh::protocol::lobby

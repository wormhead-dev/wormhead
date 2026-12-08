// SPDX-License-Identifier: GPL-3.0-or-later
#include <pages/join_game_page.hh>

#include <online/host_place.hh>

#include <wh/protocol/wormnet/irc.hh>

#include <spdlog/spdlog.h>

#include <algorithm>
#include <charconv>
#include <cstddef>
#include <format>
#include <span>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

namespace wh::app {

namespace {

constexpr std::string_view ROW_ID = "join-row-";
// What a head asks for as it is pressed, with its row's key after it
// (pages/join-game.rml).
constexpr std::string_view HOST_ACTION = "join:host:";
// What a game asks for as its row or JOIN GAME is pressed, with its row's
// key after it.
constexpr std::string_view JOIN_ACTION = "join:game:";
constexpr std::int64_t MS_A_SECOND = 1000;

// A row with every field a row has, each empty: the bindings read every
// field of every row, a head's and a game's alike.
rmlui::PageFields blank_row() {
    return {{"head", false},
            {"title", std::string()},
            {"topic", std::string()},
            {"players", std::string()},
            {"local", false},
            {"empty_note", std::string()},
            {"name", std::string()},
            {"host", std::string()},
            {"country", std::string()},
            {"password", false},
            {"first", false},
            {"last", false}};
}

std::string players_text(std::int32_t players) { return std::format("{} player{}", players, players == 1 ? "" : "s"); }

std::string_view empty_note(const wormnet::ListedRoom& room) {
    if (!room.read) {
        return "This room's games couldn't be read.";
    }

    return room.games.empty() ? "No games in this room right now." : "";
}

// A section's head: a room's, or with none the local network's, which says
// so when it has no game.
rmlui::PageFields head_fields(const wormnet::ListedRoom* room, bool local_games) {
    rmlui::PageFields row = blank_row();
    row["head"] = true;
    row["local"] = room == nullptr;
    if (room == nullptr) {
        row["title"] = std::string(LOCAL_NETWORK_NAME);
        row["empty_note"] = std::string(local_games ? "" : "No games on your local network right now.");
        return row;
    }

    row["title"] = room->name;
    row["topic"] = room->topic;
    row["players"] = players_text(room->players);
    row["empty_note"] = std::string(empty_note(*room));
    return row;
}

rmlui::PageFields game_fields(const wormnet::ListedGame& game) {
    rmlui::PageFields row = blank_row();
    row["name"] = game.name;
    row["host"] = std::format("Hosted by {}", game.host);
    row["country"] = game.country;
    row["password"] = game.password;
    return row;
}

// The rows' fields; `local_games`, whether the local network has games.
rmlui::PageRows list_rows(std::span<const JoinGameRow> rows, bool local_games) {
    rmlui::PageRows fields;
    for (std::size_t at = 0; at < rows.size(); ++at) {
        const JoinGameRow& row = rows[at];
        rmlui::PageFields& each =
            fields.emplace_back(row.game == nullptr ? head_fields(row.room, local_games) : game_fields(*row.game));
        each["first"] = at == 0;
        each["last"] = at + 1 == rows.size();
    }

    return fields;
}

bool is_game(const JoinGameRow& row) { return row.game != nullptr; }

bool up(wormnet::ListStatus status) { return status == wormnet::ListStatus::UP; }

bool waiting(wormnet::ListStatus status) { return status == wormnet::ListStatus::CONNECTING; }

std::string read_note(const JoinGameStatus& status) {
    if (waiting(status.status)) {
        return {};
    }

    if (up(status.status)) {
        if (status.reading || !status.read_ago_s) {
            return "Reading…";
        }

        return std::format("Read {} s ago", *status.read_ago_s);
    }

    return status.reading ? std::string("Trying again…") : std::format("Trying again in {} s", status.next_read_in_s);
}

std::string tray_note(const JoinGameShown& shown) {
    // A section tells of its own games, or that it has none.
    if (up(shown.status.status) || waiting(shown.status.status)) {
        return {};
    }

    return "Games on your local network still show up here. Games from WormNET appear as soon as the server answers.";
}

// The lit game's place among the games, or how many there are.
std::string place_note(std::span<const JoinGameRow> rows, std::optional<std::size_t> lit) {
    const auto count = static_cast<std::size_t>(std::ranges::count_if(rows, is_game));
    if (lit && *lit < rows.size() && is_game(rows[*lit])) {
        const auto place = static_cast<std::size_t>(std::ranges::count_if(rows.first(*lit + 1), is_game));
        return std::format("{} of {}", place, count);
    }

    return count == 0 ? std::string() : std::format("{} game{}", count, count == 1 ? "" : "s");
}

// The lit row's room and what the room is for; for the local network's
// section, that it is it.
std::string help_text(std::span<const JoinGameRow> rows, std::optional<std::size_t> lit) {
    if (!lit || *lit >= rows.size()) {
        return "Up and down move through the rooms and their games.";
    }

    const JoinGameRow& row = rows[*lit];
    if (row.room == nullptr) {
        return row.game == nullptr ? std::string("Games on your local network.")
                                   : std::format("{} is a game on your local network.", row.game->name);
    }

    const wormnet::ListedRoom& room = *row.room;
    return room.topic.empty() ? room.name : std::format("{}: {}", room.name, room.topic);
}

// Up from JOIN GAME: the row lit last, or the last row when none was.
std::string join_up(std::span<const JoinGameRow> rows, std::optional<std::size_t> lit) {
    const std::size_t last = rows.size() - 1;
    return std::format("#{}", join_row_id(lit && *lit < last ? *lit : last));
}

// The lit row's game, when it is one.
const wormnet::ListedGame* lit_game(std::span<const JoinGameRow> rows, std::optional<std::size_t> lit) {
    return lit && *lit < rows.size() ? rows[*lit].game : nullptr;
}

bool can_join(std::span<const JoinGameRow> rows, std::optional<std::size_t> lit) {
    return lit_game(rows, lit) != nullptr;
}

// What JOIN GAME asks for: the lit game joined, when a game is lit.
std::string join_action(std::span<const JoinGameRow> rows, std::optional<std::size_t> lit) {
    if (!lit || !can_join(rows, lit)) {
        return {};
    }

    return std::format("{}{}", JOIN_ACTION, *lit);
}

std::string dot(wormnet::ListStatus status) {
    if (waiting(status)) {
        return "waiting";
    }

    return up(status) ? "up" : "down";
}

}  // namespace

JoinGameStatus join_game_status(const wormnet::GameList& list, const wormnet::GameListOptions& wormnet_options,
                                std::int64_t now) {
    const std::int64_t read_at = list.read_at();
    return {.status = list.status(),
            .reading = list.reading(),
            .server = wormnet_options.host,
            .server_message = list.server_message(),
            .nick = protocol::wormnet::irc::nick_from(wormnet_options.name),
            .read_ago_s = read_at < 0 ? std::nullopt : std::optional((now - read_at) / MS_A_SECOND),
            // A second begun counts: the line says 1 s until the read starts.
            .next_read_in_s = std::max<std::int64_t>(0, (list.next_read() - now + MS_A_SECOND - 1) / MS_A_SECOND)};
}

std::string join_game_status_text(const JoinGameStatus& status) {
    switch (status.status) {
    case wormnet::ListStatus::CONNECTING:
        return "Connecting to WormNET…";
    case wormnet::ListStatus::UP:
        return status.server;
    case wormnet::ListStatus::UNREACHABLE:
        return "Can't reach WormNET.";
    case wormnet::ListStatus::REFUSED:
        // The server's own words, when it sent some.
        return status.server_message.empty() ? std::string("WormNET refused this connection.") : status.server_message;
    case wormnet::ListStatus::NAME_REFUSED:
        return std::format("WormNET didn't accept the name {}.", status.nick);
    case wormnet::ListStatus::BANNED:
        return "WormNET refused this connection.";
    }

    return {};
}

std::vector<JoinGameRow> join_game_rows(std::span<const wormnet::ListedGame> local,
                                        std::span<const wormnet::ListedRoom> rooms) {
    // The local network's head, where a game is hosted there, has no games
    // under it as often as not.
    std::vector<JoinGameRow> rows{JoinGameRow{}};
    for (const wormnet::ListedGame& game : local) {
        rows.push_back({.room = nullptr, .game = &game});
    }

    for (const wormnet::ListedRoom& room : rooms) {
        rows.push_back({.room = &room, .game = nullptr});
        for (const wormnet::ListedGame& game : room.games) {
            rows.push_back({.room = &room, .game = &game});
        }
    }

    return rows;
}

bool is_head(const JoinGameRow& row) { return row.game == nullptr; }

rmlui::PageValues join_game_values(const JoinGameShown& shown) {
    const std::vector<JoinGameRow> rows = join_game_rows(shown.local, shown.rooms);
    const bool reads = up(shown.status.status) || waiting(shown.status.status);
    return {
        {"rows", list_rows(rows, !shown.local.empty())},
        {"place_note", place_note(rows, shown.lit)},
        {"tray_note", tray_note(shown)},
        {"dot", dot(shown.status.status)},
        {"status", join_game_status_text(shown.status)},
        {"read_note", read_note(shown.status)},
        {"read_hint", std::string(reads ? "Read the list again" : "Try again now")},
        {"help", help_text(rows, shown.lit)},
        {"join_up", join_up(rows, shown.lit)},
        {"host_hint", shown.lit && *shown.lit < rows.size() && is_head(rows[*shown.lit])},
        {"can_join", can_join(rows, shown.lit)},
        {"join_action", join_action(rows, shown.lit)},
        {"lit", std::string()},
    };
}

std::string join_row_id(std::size_t row) { return std::format("{}{}", ROW_ID, row); }

std::optional<std::size_t> join_row(std::string_view id) {
    return id.starts_with(ROW_ID) ? join_lit(id.substr(ROW_ID.size())) : std::nullopt;
}

std::optional<std::size_t> join_lit(std::string_view key) {
    std::size_t row = 0;
    const char* const first = key.data();
    const char* const end = first + key.size();
    const auto [parsed, error] = std::from_chars(first, end, row);
    if (error != std::errc() || parsed != end || key.empty()) {
        return std::nullopt;
    }

    return row;
}

std::optional<std::size_t> host_asked(std::string_view action) {
    return action.starts_with(HOST_ACTION) ? join_lit(action.substr(HOST_ACTION.size())) : std::nullopt;
}

std::optional<std::size_t> join_asked(std::string_view action) {
    return action.starts_with(JOIN_ACTION) ? join_lit(action.substr(JOIN_ACTION.size())) : std::nullopt;
}

std::expected<void, std::string> add_join_game_model(rmlui::UI& ui) {
    return ui.add_model(JOIN_GAME_MODEL, join_game_values({}));
}

void show_join_game(rmlui::UI& ui, const JoinGameShown& shown, rmlui::PageValues& values) {
    rmlui::PageValues now = join_game_values(shown);
    for (const auto& [name, value] : now) {
        // The page's own: a row's focus-shows sets it.
        if (name == "lit") {
            continue;
        }

        const auto before = values.find(name);
        if (before != values.end() && before->second == value) {
            continue;
        }

        if (const auto set = ui.set_value(JOIN_GAME_MODEL, name, value); !set) {
            spdlog::error("the WormNET page can't show {}: {}", name, set.error());
        }
    }

    values = std::move(now);
}

}  // namespace wh::app

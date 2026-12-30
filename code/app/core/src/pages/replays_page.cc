// SPDX-License-Identifier: GPL-3.0-or-later
#include <pages/replays_page.hh>

#include <spdlog/spdlog.h>

#include <algorithm>
#include <charconv>
#include <cstddef>
#include <cstdint>
#include <format>
#include <memory>
#include <string>
#include <system_error>
#include <vector>

namespace wh::app {

namespace {

constexpr std::string_view PLAY_ACTION = "replays:play:";
constexpr std::string_view ROW_ID = "replay-";
constexpr std::string_view NO_NAVIGATION = "none";
// The picture replays.rml's card shows as the map.
constexpr std::string_view MAP_PICTURE = "replay-map";

// Who played: two sides as "1-UP, 2-UP against CPU 1", the teams of one
// alliance together in the order of their slots; more sides by their
// number, since the card lists the teams under it.
std::string sides_of(const std::vector<game::ReplayTeam>& teams) {
    std::vector<std::int32_t> alliances;
    for (const game::ReplayTeam& team : teams) {
        if (std::ranges::find(alliances, team.alliance) == alliances.end()) {
            alliances.push_back(team.alliance);
        }
    }

    if (alliances.size() > 2) {
        return std::format("{}-way match", alliances.size());
    }

    std::string sides;
    for (const std::int32_t alliance : alliances) {
        std::string side;
        for (const game::ReplayTeam& team : teams) {
            if (team.alliance == alliance) {
                side += side.empty() ? team.name : std::format(", {}", team.name);
            }
        }

        sides += sides.empty() ? side : std::format(" against {}", side);
    }

    return sides;
}

rmlui::PageRows team_rows(const std::vector<game::ReplayTeam>& teams) {
    rmlui::PageRows rows;
    rows.reserve(teams.size());
    for (const game::ReplayTeam& team : teams) {
        rows.push_back({{"name", team.name},
                        {"colour", std::format("team-{}", team.alliance)},
                        {"worms", std::format("{} worm{}", team.worms, team.worms == 1 ? "" : "s")}});
    }

    return rows;
}

constexpr std::uint64_t MS_A_SECOND = 1000;
constexpr std::uint64_t SECONDS_A_MINUTE = 60;
constexpr std::uint64_t MINUTES_AN_HOUR = 60;

// "6:05", or "1:02:05" from an hour on, in whole seconds.
std::string length_text(std::uint64_t length_ms) {
    const std::uint64_t all_seconds = length_ms / MS_A_SECOND;
    const std::uint64_t seconds = all_seconds % SECONDS_A_MINUTE;
    const std::uint64_t all_minutes = all_seconds / SECONDS_A_MINUTE;
    const std::uint64_t minutes = all_minutes % MINUTES_AN_HOUR;
    const std::uint64_t hours = all_minutes / MINUTES_AN_HOUR;
    if (hours != 0) {
        return std::format("{}:{:02}:{:02}", hours, minutes, seconds);
    }

    return std::format("{}:{:02}", minutes, seconds);
}

// The game that recorded it. WORMHEAD gives a recording of the original
// game's rules 3.8.1's stamp, since 3.8.1 plays it too.
std::string made_with(const game::ReplayFacts& facts) {
    if (facts.wormhead) {
        return "WORMHEAD";
    }

    return facts.made_by_3_8_1 ? "3.8.1" : "Another version";
}

}  // namespace

rmlui::PageValues replays_values(const ReplaysShown& shown) {
    const std::size_t listed = std::min(shown.entries.size(), MOST_REPLAYS_LISTED);
    rmlui::PageRows rows;
    rows.reserve(listed);
    for (std::size_t row = 0; row < listed; ++row) {
        const game::ReplayEntry& entry = shown.entries[row];
        rows.push_back({{"title", entry.title},
                        // An old row's tag takes the kind's place.
                        {"kind", entry.too_old ? std::string() : entry.kind},
                        {"date", entry.date},
                        {"action", std::format("{}{}", PLAY_ACTION, row)},
                        {"old", entry.too_old}});
    }

    const std::size_t count = shown.entries.size();
    const bool more = count > listed;
    const bool old = std::ranges::any_of(shown.entries.first(listed), &game::ReplayEntry::too_old);
    return {
        {"listed", listed != 0},
        {"rows", std::move(rows)},
        {"count_note", std::format("{} recording{}", count, count == 1 ? "" : "s")},
        {"more", more},
        {"more_note", more ? std::format("The newest {} of {} recordings are listed", listed, count) : std::string()},
        {"old_note", old},
        {"play_hint", listed != 0},
        {"no_game", !shown.has_game},
        {"empty", shown.has_game && shown.entries.empty()},
        {"lit", std::string()},
        {"card", false},
        {"card_title", std::string()},
        {"card_when", std::string()},
        {"card_old", false},
        {"card_action", std::string()},
        {"card_back", std::string(NO_NAVIGATION)},
        {"place_note", std::string()},
        {"row_right", std::string(NO_NAVIGATION)},
        {"card_facts", false},
        {"card_teams", rmlui::PageRows{}},
        {"card_length", std::string()},
        {"card_made", std::string()},
        {"card_map_box", false},
        {"card_map", false},
    };
}

std::string replay_row_id(std::size_t row) { return std::format("{}{}", ROW_ID, row); }

std::optional<rmlui::PageValues> replay_card_values(std::span<const game::ReplayEntry> entries, std::size_t row,
                                                    const std::optional<game::ReplayFacts>& facts) {
    if (row >= std::min(entries.size(), MOST_REPLAYS_LISTED)) {
        return std::nullopt;
    }

    const game::ReplayEntry& entry = entries[row];
    const bool old = facts ? game::too_old(facts->logic_version) : entry.too_old;
    const bool sides = facts && !facts->teams.empty();
    return rmlui::PageValues{
        {"card", true},
        {"card_title", sides ? sides_of(facts->teams) : entry.title},
        {"card_when", entry.kind.empty() ? entry.date : std::format("{} · {}", entry.kind, entry.date)},
        {"card_old", old},
        {"play_hint", !old},
        {"card_action", old ? std::string() : std::format("{}{}", PLAY_ACTION, row)},
        {"card_back", std::format("#{}", replay_row_id(row))},
        {"place_note", std::format("{} of {}", row + 1, entries.size())},
        {"row_right", old ? std::string(NO_NAVIGATION) : std::string("#card-play")},
        {"card_facts", facts.has_value()},
        {"card_teams", facts ? team_rows(facts->teams) : rmlui::PageRows{}},
        {"card_length", facts && facts->length_ms ? length_text(*facts->length_ms) : std::string()},
        {"card_made", facts ? made_with(*facts) : std::string()},
        {"card_map_box", true},
        {"card_map", false},
    };
}

std::expected<void, std::string> add_replays_model(rmlui::UI& ui) {
    return ui.add_model(REPLAYS_MODEL, replays_values({}));
}

void show_replays(rmlui::UI& ui, const ReplaysShown& shown) {
    for (const auto& [name, value] : replays_values(shown)) {
        if (const auto set = ui.set_value(REPLAYS_MODEL, name, value); !set) {
            spdlog::error("the Replays page can't show {}: {}", name, set.error());
        }
    }

    ui.set_page_class(LISTED_CLASS, !shown.entries.empty());
}

void show_replay_card(rmlui::UI& ui, std::span<const game::ReplayEntry> entries, std::size_t row,
                      const std::optional<game::ReplayFacts>& facts) {
    const auto values = replay_card_values(entries, row, facts);
    if (!values) {
        return;
    }

    for (const auto& [name, value] : *values) {
        if (const auto set = ui.set_value(REPLAYS_MODEL, name, value); !set) {
            spdlog::error("the Replays page's card can't show {}: {}", name, set.error());
        }
    }
}

void show_replay_map(rmlui::UI& ui, const std::optional<game::MapPicture>& picture) {
    bool shown = false;
    if (picture) {
        const auto set = ui.set_picture(
            MAP_PICTURE, rmlui::Picture{.width = picture->width, .height = picture->height, .rgba = picture->rgba});
        if (!set) {
            spdlog::error("the Replays page's card can't show the map: {}", set.error());
        }

        shown = set.has_value();
    }

    spdlog::debug("the Replays card {}", shown ? "shows the lit recording's map" : "has no map");
    for (const char* const name : {"card_map_box", "card_map"}) {
        if (const auto set = ui.set_value(REPLAYS_MODEL, name, shown); !set) {
            spdlog::error("the Replays page's card can't show {}: {}", name, set.error());
        }
    }
}

std::optional<std::size_t> replay_chosen(std::string_view action) {
    if (!action.starts_with(PLAY_ACTION)) {
        return std::nullopt;
    }

    const std::string_view digits = action.substr(PLAY_ACTION.size());
    std::size_t row = 0;
    const char* const end = std::to_address(digits.end());
    const auto [parsed, error] = std::from_chars(std::to_address(digits.begin()), end, row);
    if (error != std::errc() || parsed != end || digits.empty()) {
        return std::nullopt;
    }

    return row;
}

}  // namespace wh::app

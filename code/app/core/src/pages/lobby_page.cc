// SPDX-License-Identifier: GPL-3.0-or-later
#include <pages/lobby_page.hh>

#include <online/join_end_text.hh>
#include <pages/field_text.hh>
#include <pages/lobby_rounds.hh>
#include <pages/scheme_texts.hh>
#include <pages/team_steps.hh>
#include <pages/team_texts.hh>

#include <wh/game/match/match_teams.hh>
#include <wh/game/schemes/match_scheme.hh>
#include <wh/network/endpoint.hh>
#include <wh/protocol/lobby/chat_box.hh>
#include <wh/protocol/lobby/messages.hh>
#include <wh/protocol/wormnet/host_address.hh>

#include <spdlog/spdlog.h>

#include <algorithm>
#include <array>
#include <charconv>
#include <cstddef>
#include <cstdint>
#include <format>
#include <iterator>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <variant>
#include <vector>

namespace wh::app {

namespace {

constexpr std::string_view ABOUT = "about";
constexpr std::string_view LEAVE_ASKED = "leave_asked";
constexpr std::string_view MAP_WINDOW = "map_window";
constexpr std::string_view REMOVE_ASKED = "remove_asked";
constexpr std::string_view REMOVE_TITLE = "remove_title";
// What a player's row asks for, on the host's side in the lobby, with its
// place; what it says about itself as it is lit, and the sound of its press.
constexpr std::string_view ASK_REMOVE_ACTION = "lobby:ask-remove:";
constexpr std::string_view PLAYER_SHOWS = "lobby.about=player";
constexpr std::string_view GUEST_SHOWS = "lobby.about=guest";
// Say's actions, as it reports its line (pages/lobby.rml).
constexpr std::string_view TYPED_ACTION = "lobby:say:";
constexpr std::string_view SENT_ACTION = "lobby:send:";
// The password box's, as it changes and as Enter sends it, and JOIN's.
constexpr std::string_view PASSWORD_TYPED_ACTION = "lobby:password:";
constexpr std::string_view PASSWORD_SENT_ACTION = "lobby:join:";
constexpr std::string_view JOIN_ACTION = "lobby:join";
constexpr std::int64_t MS_A_SECOND = 1000;
// What the ids of the Players panel's rows start with, and of the Teams
// panel's teams, by their places.
constexpr std::string_view PLAYER_ID = "player-";
constexpr std::string_view TEAM_ID = "team-";
// The places of the Teams panel's each column.
constexpr std::size_t COLUMN_PLACES = protocol::lobby::TEAM_SLOTS / 2;
// The players' list scrolls, and RmlUi's own navigation neither leaves a
// scrolling box nor enters one, so the rows next to it name where Left and
// Right go, and the page class PLAYERS_CLASS leads the tabs down to it
// (pages/menu.rcss). Its own reaches past a free place too, so a team's row
// names where Down goes.
constexpr std::string_view AUTO_NAVIGATION = "auto";
constexpr std::string_view NO_NAVIGATION = "none";
constexpr std::string_view MATCH_FIRST = "#match-scheme";
constexpr std::string_view PLAYERS_CLASS = "lobby-players";
// What Add your team asks for: Add a team, as from Match setup.
constexpr std::string_view ADD_TEAM_ACTION = "match:add-team";
// The host's Map row for a map file, which WA.exe's map list leaves
// empty, as it names only the library's maps.
constexpr std::string_view OWN_MAP_NAME = "Your map";
// What the Teams panel's controls ask for: a Teams window's actions
// (team_step) after it.
constexpr std::string_view LOBBY_ACTION = "lobby:";
// The open team's controls, Colour to Take out.
constexpr std::array<std::string_view, 4> OPEN_TEAM_CONTROLS{OPEN_TEAM_COLOUR_ID, "lobby-team-worms",
                                                             "lobby-team-handicap", "lobby-team-remove"};
// What a press on a team of the player's own in a game joined asks for:
// the team in a slot taken back.
constexpr std::string_view TAKE_BACK_ACTION = "lobby:take-back:";
// The ready switch under the players' list, where Down goes from its last
// row, or between rounds the host's START.
constexpr std::string_view READY_SWITCH = "#lobby-ready";
// Add a bot, between the two.
constexpr std::string_view ADD_BOT_ROW = "#lobby-add-bot";
constexpr std::string_view BOT_SHOWS = "bot_shows";
// What the footer tells about a team between rounds.
constexpr std::string_view ROUND_TEAM_ABOUT = "round-team";

using protocol::lobby::HostStage;
using protocol::lobby::Step;

const LobbyHosting* host_side(const LobbyShown& shown) { return std::get_if<LobbyHosting>(&shown.side); }

bool failed(const LobbyHosting& hosting) {
    return hosting.status == wormnet::HostedStatus::FAILED || hosting.status == wormnet::HostedStatus::CLOSED;
}

// Whether the host's lobby takes changes and starts: open, or back from the
// rounds of a match, off the lists.
bool takes_changes(const LobbyHosting& hosting) {
    return hosting.stage == HostStage::LOBBY &&
           (hosting.status == wormnet::HostedStatus::OPEN || hosting.status == wormnet::HostedStatus::STARTED);
}

// The players the page lists: until the host's lobby opens, the host alone.
std::vector<wormnet::LobbyPlayer> players_in(const LobbyShown& shown) {
    const LobbyHosting* hosting = host_side(shown);
    if (hosting == nullptr || !shown.players.empty() || failed(*hosting)) {
        return {shown.players.begin(), shown.players.end()};
    }

    return {{.nick = std::string(shown.host), .host = true, .ready = false}};
}

// The place of the team whose controls show: the host's alone, and none
// between rounds.
std::optional<std::size_t> open_team(const LobbyShown& shown) {
    const LobbyHosting* hosting = host_side(shown);
    return hosting == nullptr || shown.rounds ? std::nullopt : hosting->open_team;
}

// Whether the player may bring a team: never between rounds.
bool can_add(const LobbyShown& shown) { return shown.can_add && !shown.rounds; }

// Right from player row `row`: the team beside it in the left column, the
// last there below it, or the Match panel when there is no team.
std::string player_right(std::size_t row, std::size_t teams) {
    if (teams == 0) {
        return std::string(MATCH_FIRST);
    }

    return std::format("#{}{}", TEAM_ID, std::min(row, std::min(teams, COLUMN_PLACES) - 1));
}

// Whose row it is: the host's, and the player's own: on the host's side the
// host's, in a game joined the one with the join's nick.
std::string role(const wormnet::LobbyPlayer& player, const LobbyShown& shown) {
    const auto* join = std::get_if<LobbyJoin>(&shown.side);
    const bool own = join == nullptr ? player.host : player.nick == join->nick;
    if (player.host) {
        return own ? "Host · you" : "Host";
    }

    return own ? "You" : "";
}

// Whether the player's ready switch shows: the host's in the lobby and on
// the end screen while the next round can be played, a player's in the
// game's lobby and on the end screen.
bool ready_shows(const LobbyShown& shown) {
    const auto* join = std::get_if<LobbyJoin>(&shown.side);
    if (join == nullptr) {
        return !shown.rounds || (!shown.rounds->match_over && shown.rounds->next_round_shows);
    }

    return shown.rounds ? !shown.rounds->match_over : join->step == Step::LOBBY;
}

// Whether Say shows, as the player's chat box sends: the host's always,
// a player's while it is in the game, in its lobby and between rounds.
bool say_shows(const LobbyShown& shown) {
    const auto* join = std::get_if<LobbyJoin>(&shown.side);
    if (join == nullptr) {
        return true;
    }

    return join->step == Step::LOBBY || join->step == Step::END_SCREEN || join->step == Step::MATCH_OVER;
}

// Whether the host's START shows: always but on an end screen with too few
// sides left for the next round.
bool start_shows(const std::optional<LobbyRounds>& rounds) {
    return !rounds || rounds->match_over || rounds->next_round_shows;
}

// Whether Add a bot shows: in the host's lobby, never between rounds.
bool bot_shows(const LobbyShown& shown) {
    const LobbyHosting* hosting = host_side(shown);
    return hosting != nullptr && hosting->bot_place != BotPlace::NONE && !shown.rounds;
}

// What the footer tells of Add a bot, or why it adds none.
std::string_view bot_help(BotPlace place) {
    switch (place) {
    case BotPlace::NONE:
        break;
    case BotPlace::FREE:
        return "A player the game plays itself, with a team of its own. It walks, picks weapons and fires at random.";
    case BotPlace::TURNS:
        return "Bots play simultaneous turns only: set Turn mode in All rules, on the WORMHEAD tab.";
    case BotPlace::FULL:
        return "The game has no place for one more team. Remove a player to make room.";
    case BotPlace::CLOSED:
        return "To let more players in, close the game and host it again.";
    }

    return {};
}

// Down from a player row: from the last, Add a bot or the player's ready
// switch while they show, or between rounds the host's START, or with none
// Back to the lobby.
std::string player_down(const LobbyShown& shown, bool last) {
    if (!last) {
        return std::string(AUTO_NAVIGATION);
    }

    if (bot_shows(shown)) {
        return std::string(ADD_BOT_ROW);
    }

    if (ready_shows(shown)) {
        return std::string(READY_SWITCH);
    }

    if (host_side(shown) == nullptr || !shown.rounds) {
        return std::string(NO_NAVIGATION);
    }

    return std::format("#{}", start_shows(shown.rounds) ? START_ID : BACK_TO_LOBBY_ID);
}

rmlui::PageRows player_rows(const LobbyShown& shown, std::span<const wormnet::LobbyPlayer> players, std::size_t teams) {
    const bool back = everyone_back(players);
    rmlui::PageRows rows;
    for (const wormnet::LobbyPlayer& player : players) {
        const std::size_t row = rows.size();
        PlayerChip chip = player_chip(player, shown, back);
        // The host sends a player away from the lobby, as WA.exe's host
        // does with a double click on its row; not once the game started.
        const LobbyHosting* host = host_side(shown);
        const bool removable = row > 0 && host != nullptr && host->stage == protocol::lobby::HostStage::LOBBY;
        rows.push_back({{"id", std::format("{}{}", PLAYER_ID, row)},
                        {"action", removable ? std::format("{}{}", ASK_REMOVE_ACTION, player.nick) : std::string()},
                        {"sound", std::string(removable ? "click" : "refused")},
                        {"shows", std::string(removable ? GUEST_SHOWS : PLAYER_SHOWS)},
                        {"nick", player.nick},
                        {"role", role(player, shown)},
                        {"chip", std::string(chip.chip)},
                        {"state", std::move(chip.state)},
                        {"right", player_right(row, teams)},
                        {"down", player_down(shown, row + 1 == players.size())}});
    }

    return rows;
}

// Left from the left column's place `place`: the player row beside it, the
// last one above it.
std::string place_left(std::size_t place, std::size_t players) {
    if (place >= COLUMN_PLACES) {
        return std::string(AUTO_NAVIGATION);
    }

    if (players == 0) {
        return std::string(NO_NAVIGATION);
    }

    return std::format("#{}{}", PLAYER_ID, std::min(place, players - 1));
}

// Down from place `place`: the team under it in its column, past the
// column's last the open team's Colour, or else none.
std::string place_down(std::size_t place, std::size_t teams, bool open) {
    const std::size_t below = place + 1;
    if (below % COLUMN_PLACES != 0 && below < teams) {
        return std::string(AUTO_NAVIGATION);
    }

    return open ? std::format("#{}", OPEN_TEAM_COLOUR_ID) : std::string(NO_NAVIGATION);
}

// Left from the Match panel: the teams, or the players when there is none.
std::string match_left(std::size_t teams, std::size_t players) {
    if (teams != 0) {
        return std::string(AUTO_NAVIGATION);
    }

    return players == 0 ? std::string(NO_NAVIGATION) : std::format("#{}0", PLAYER_ID);
}

std::string team_line(const wormnet::LobbyTeamRow& team) {
    return team.owner.empty() ? worms_text(team.worms) : std::format("{} · {}", team.owner, worms_text(team.worms));
}

// What the footer tells about a place as it is lit: Add your team, a team
// of the player's own that a press takes back, another team, or a team
// between rounds.
std::string_view place_about(const LobbyShown& shown, bool add, bool taken_back) {
    if (add) {
        return "add-team";
    }

    if (shown.rounds) {
        return ROUND_TEAM_ABOUT;
    }

    return taken_back ? "own-team" : "team";
}

// The place `place` of the panel, team `team`'s or a free one, Add your
// team in the first free one while the host can add a team.
rmlui::PageFields team_place(std::size_t place, const wormnet::LobbyTeamRow* team, const LobbyShown& shown,
                             std::size_t players) {
    const std::size_t teams = lobby_team_rows(shown);
    const bool add = can_add(shown) && place == shown.teams.size();
    std::string action(add ? ADD_TEAM_ACTION : "");
    // The host's controls of a team, while the lobby takes changes; in a
    // game joined, a team of the player's own taken back while it is in the
    // lobby.
    const LobbyHosting* hosting = host_side(shown);
    const auto* join = std::get_if<LobbyJoin>(&shown.side);
    const bool taken_back =
        team != nullptr && join != nullptr && team->owner == join->nick && join->step == Step::LOBBY;
    if (team != nullptr && hosting != nullptr && takes_changes(*hosting)) {
        action = std::format("{}{}", LOBBY_ACTION, team_open_action(team->slot));
    } else if (taken_back) {
        action = std::format("{}{}", TAKE_BACK_ACTION, team->slot);
    }

    const std::optional<std::size_t> open = open_team(shown);

    rmlui::PageFields fields{{"id", lobby_team_id(place)},
                             {"filled", team != nullptr},
                             {"add", add},
                             {"about", std::string(place_about(shown, add, taken_back))},
                             {"open", open == place},
                             {"action", std::move(action)},
                             {"name", std::string()},
                             {"line", std::string()},
                             {"handicap", std::string()},
                             {"colour", std::string()},
                             {"left", place_left(place, players)},
                             {"down", place_down(place, teams, open.has_value())}};
    fields.merge(place_wins(shown, team));
    if (team != nullptr) {
        fields["name"] = team->name;
        fields["line"] = team_line(*team);
        fields["handicap"] = std::string(handicap_mark(team->handicap));
        if (team->colour < game::TEAM_COLOURS) {
            fields["colour"] = std::format("team-{}", team->colour);
        }
    }

    return fields;
}

// A column's places, from the lobby's team `first` on.
rmlui::PageRows team_places(const LobbyShown& shown, std::size_t first, std::size_t players) {
    rmlui::PageRows places;
    for (std::size_t place = first; place < first + COLUMN_PLACES; ++place) {
        places.push_back(team_place(place, place < shown.teams.size() ? &shown.teams[place] : nullptr, shown, players));
    }

    return places;
}

std::string_view chat_kind(wormnet::ChatKind kind) {
    switch (kind) {
    case wormnet::ChatKind::EVERYONE:
        break;
    case wormnet::ChatKind::ACTION:
        return "action";
    case wormnet::ChatKind::PRIVATE:
        return "private";
    case wormnet::ChatKind::SENT_PRIVATE:
        return "sent-private";
    }

    return "everyone";
}

// The lines oldest first, the newest at the bottom.
rmlui::PageRows chat_lines(std::span<const wormnet::LobbyChatLine> chat) {
    rmlui::PageRows lines;
    for (const wormnet::LobbyChatLine& line : chat) {
        // An action's text starts with its sender's nick.
        const bool action = line.kind == wormnet::ChatKind::ACTION;
        lines.push_back({{"kind", std::string(chat_kind(line.kind))},
                         {"from", action ? std::string() : line.from},
                         {"to", line.to},
                         {"text", line.text}});
    }

    return lines;
}

// Whether a game hosted directly is listed at a private address, as from
// behind a router, which no player outside the local network reaches.
bool listed_privately(const LobbyHosting& hosting) {
    const std::optional<std::uint32_t> address = network::written_address(hosting.listed_at);
    return address && protocol::wormnet::private_address(*address);
}

// The Map row's words: the map's name in the map library, or on the
// host's side a map file's, the host's own.
std::string map_name(const LobbyShown& shown) {
    return shown.map.empty() && std::holds_alternative<LobbyHosting>(shown.side) ? std::string(OWN_MAP_NAME)
                                                                                 : std::string(shown.map);
}

std::string status_text(const LobbyShown& shown, const LobbyHosting& hosting) {
    switch (hosting.status) {
    case wormnet::HostedStatus::REACHING_PROXY:
        return "Reaching the WormNAT2 proxy…";
    case wormnet::HostedStatus::LISTING:
        return std::format("Listing the game in {}…", shown.room.value_or(""));
    case wormnet::HostedStatus::STARTED:
        // Back from the rounds of a match, off the lists.
        return hosting.stage == HostStage::LOBBY ? "Back in the lobby: nobody new can join" : "The game started.";
    case wormnet::HostedStatus::OPEN:
        if (!shown.room) {
            return "Open on your local network";
        }

        // The players in stay; nobody more comes through the proxy.
        if (hosting.proxy_lost) {
            return "The WormNAT2 proxy left: nobody more can join.";
        }

        if (hosting.listed_at.empty()) {
            return std::format("Open in {}", *shown.room);
        }

        return listed_privately(hosting)
                   ? std::format("Open in {} at {}: only your network can reach it", *shown.room, hosting.listed_at)
                   : std::format("Open in {} at {}", *shown.room, hosting.listed_at);
    case wormnet::HostedStatus::FAILED:
        return hosted_error_text(hosting.error, hosting.server_message);
    case wormnet::HostedStatus::CLOSED:
        break;
    }

    return "Closed.";
}

// How the join stands.
std::string status_text(const LobbyShown& shown, const LobbyJoin& join) {
    switch (join.step) {
    case Step::CONNECTING:
    case Step::JOINING:
        return join.password_sent ? std::format("Sending the password to {}…", shown.name)
                                  : std::format("Joining {}…", shown.name);
    case Step::LOBBY:
    case Step::END_SCREEN:
    case Step::MATCH_OVER:
        return shown.room ? std::format("In the game, in {}", *shown.room)
                          : std::string("In the game, on your local network");
    case Step::ENDED:
        break;
    }

    const std::string why = join_end_text(join.end);
    return why.empty() ? std::string("You left the game.") : why;
}

std::string dot(const LobbyHosting& hosting) {
    if (failed(hosting) || hosting.proxy_lost) {
        return "down";
    }

    return hosting.status == wormnet::HostedStatus::OPEN || hosting.status == wormnet::HostedStatus::STARTED
               ? "up"
               : "waiting";
}

std::string dot(const LobbyJoin& join) {
    switch (join.step) {
    case Step::CONNECTING:
    case Step::JOINING:
        return "waiting";
    case Step::LOBBY:
    case Step::END_SCREEN:
    case Step::MATCH_OVER:
        return "up";
    case Step::ENDED:
        break;
    }

    return "down";
}

// Once players can find the game, the page itself says where: not once the
// proxy left.
bool findable(const LobbyHosting& hosting) {
    return hosting.status == wormnet::HostedStatus::OPEN && !hosting.proxy_lost;
}

std::string help(const LobbyHosting& hosting) {
    if (failed(hosting)) {
        return "Back goes to the WormNET page.";
    }

    if (hosting.status == wormnet::HostedStatus::STARTED) {
        return hosting.stage == HostStage::LOBBY ? "To let more players in, close the game and host it again."
                                                 : "Close the game to let the players go.";
    }

    if (hosting.proxy_lost) {
        return "The players in stay. To let more in, close the game and host it again.";
    }

    return findable(hosting) ? std::string() : std::string("The game opens on WormNET in a moment.");
}

std::string help(const LobbyJoin& join) {
    switch (join.step) {
    case Step::CONNECTING:
    case Step::JOINING:
        return "The game's host lets you in, or says why not.";
    case Step::LOBBY:
    case Step::END_SCREEN:
    case Step::MATCH_OVER:
        return "What the host and the players set shows here as they set it.";
    case Step::ENDED:
        break;
    }

    return "Back goes to the WormNET page.";
}

// The open team's controls: its name and its values, and where Up goes from
// its Colour.
rmlui::PageValues open_team_values(const LobbyShown& shown) {
    const std::size_t place = open_team(shown).value_or(shown.teams.size());
    const wormnet::LobbyTeamRow* open = place < shown.teams.size() ? &shown.teams[place] : nullptr;
    if (open == nullptr) {
        return {{"team_open", false},          {"open_row", std::string(AUTO_NAVIGATION)},
                {"open_name", std::string()},  {"open_colour", std::string()},
                {"open_worms", std::string()}, {"fewest_worms", false},
                {"most_worms", false},         {"open_handicap", std::string()}};
    }

    return {{"team_open", true},
            {"open_row", std::format("#{}", lobby_team_id(place))},
            {"open_name", open->name},
            {"open_colour", std::string(colour_name(open->colour))},
            {"open_worms", std::to_string(open->worms)},
            {"fewest_worms", open->worms <= 1},
            {"most_worms", open->worms >= game::MOST_WORMS},
            {"open_handicap", std::string(handicap_text(open->handicap))}};
}

// The players not ready, the host's row as "you".
std::string not_ready(std::span<const wormnet::LobbyPlayer> players) {
    std::vector<std::string> nicks;
    bool you = false;
    for (const wormnet::LobbyPlayer& player : players) {
        if (player.ready) {
            continue;
        }

        if (player.host) {
            you = true;
        } else {
            nicks.push_back(player.nick);
        }
    }

    return waited_for(std::move(nicks), you);
}

// What the line says of the players with several teams: their nicks, and
// "You" for the host, who is the one that reads it.
std::string several_teams_text(std::span<const std::string> nicks, std::span<const wormnet::LobbyPlayer> players) {
    std::vector<std::string> names;
    bool host_among = false;
    for (const std::string& nick : nicks) {
        const auto player = std::ranges::find(players, nick, &wormnet::LobbyPlayer::nick);
        const bool host = player != players.end() && player->host;
        host_among = host_among || host;
        names.push_back(host ? std::string("You") : nick);
    }

    return std::format("{} {} more than one team: simultaneous turns play one team each", joined(names, " and "),
                       names.size() == 1 && !host_among ? "has" : "have");
}

// What the line says of the players whose game owes its answer to new rules.
// The host's own game owes none, so every name is another player's.
std::string rules_unanswered_text(std::span<const std::string> nicks) {
    return std::format("{} {} not confirmed the new rules yet", joined(nicks, " and "),
                       nicks.size() == 1 ? "has" : "have");
}

std::string unplayable_text(const wormnet::UnplayablePlayer& player) {
    if (player.map && player.scheme) {
        return std::format("{} can't play this map or this scheme", player.nick);
    }

    return std::format("{} can't play this {}", player.nick, player.map ? "map" : "scheme");
}

// What START waits for, or that it can start: nothing until the game is
// open, and once it started; between rounds whom it waits for.
std::string start_line(const LobbyShown& shown, const LobbyHosting& hosting,
                       std::span<const wormnet::LobbyPlayer> players) {
    if (shown.rounds) {
        return host_rounds_line(*shown.rounds, players);
    }

    if (!takes_changes(hosting)) {
        return {};
    }

    const wormnet::LobbyStart& start = hosting.start;
    if (!start.teams) {
        return "Waiting for a team";
    }

    // WORMHEAD's own, told before anyone need be ready: taking a team out
    // clears every ready switch anyway.
    if (!start.several_teams.empty()) {
        return several_teams_text(start.several_teams, players);
    }

    // WORMHEAD's own too: a bot isn't ready then.
    if (hosting.bots && hosting.bot_place == BotPlace::TURNS) {
        return "Bots play simultaneous turns only";
    }

    // WORMHEAD's own: such a player can't be ready, and "Waiting for" alone
    // would not say that the switch is not what holds the start.
    if (!start.rules_unanswered.empty()) {
        return rules_unanswered_text(start.rules_unanswered);
    }

    if (!start.ready) {
        return std::format("Waiting for {}", not_ready(players));
    }

    if (!start.unplayable.empty()) {
        std::vector<std::string> lines;
        std::ranges::transform(start.unplayable, std::back_inserter(lines), unplayable_text);
        return joined(lines, ", ");
    }

    if (start.version_conflict) {
        return "A player of version 3.6.28 can't play with older versions";
    }

    // The host alone may start unready.
    return players.size() == 1 && !players.front().ready ? "You can start on your own" : "Everyone is ready";
}

// Up from what is under the players' list: its last row, none without one.
std::string last_player(std::size_t players) {
    return players == 0 ? std::string(NO_NAVIGATION) : std::format("#{}{}", PLAYER_ID, players - 1);
}

// Whether the host's START takes a press: in the lobby once it can start;
// on the end screen once everyone is back and ready, and once the match is
// over as everyone can go back to the lobby.
bool start_on(const LobbyShown& shown, const LobbyHosting& hosting) {
    if (!shown.rounds) {
        return takes_changes(hosting) && hosting.start.startable;
    }

    return shown.rounds->match_over ? shown.rounds->can_go_back : shown.rounds->can_start;
}

// The host's START, its words, what the footer tells of it, and where Up
// goes from it: the ready switch above it in the lobby and on the end
// screen, once the match is over the players' last row; and on the end
// screen the Back to the lobby under it.
rmlui::PageValues start_values(const std::optional<LobbyRounds>& rounds,
                               std::span<const wormnet::LobbyPlayer> players) {
    if (!rounds) {
        return {{"start_text", std::string("START THE GAME")},
                {"start_hint", std::string("Start the game")},
                {"start_help", std::string("Starts the game once it can: the line above says what it waits for.")},
                {"start_up", std::string(AUTO_NAVIGATION)},
                {"start_long", false},
                {"back_shows", false},
                {"back_on", false},
                {"back_help", std::string()}};
    }

    RoundsStart start = rounds_start(*rounds);
    return {{"start_text", std::move(start.text)},
            {"start_hint", std::move(start.hint)},
            {"start_help", std::move(start.help)},
            {"start_up", rounds->match_over ? last_player(players.size()) : std::string(AUTO_NAVIGATION)},
            {"start_long", rounds->match_over},
            {"back_shows", !rounds->match_over},
            {"back_on", rounds->can_go_back},
            {"back_help", back_to_lobby_help(*rounds)}};
}

// The values that read from the side the player is on. The host's: how the
// game stands on WormNET and where players find it, Say, the ready switch
// and START.
rmlui::PageValues side_values(const LobbyShown& shown, const LobbyHosting& hosting,
                              std::span<const wormnet::LobbyPlayer> players) {
    std::string count_note;
    if (!failed(hosting)) {
        // A player who left between rounds isn't here, though its row stays
        // until everyone else is back.
        const auto here =
            std::ranges::count_if(players, [](const wormnet::LobbyPlayer& player) { return !player.left; });
        count_note =
            shown.rounds ? std::format("{} here", here) : std::format("{} here, up to {}", here, hosting.most_players);
    }

    const bool changes = takes_changes(hosting) && !shown.rounds;
    rmlui::PageValues values{
        {"count_note", std::move(count_note)},
        {"dot", dot(hosting)},
        {"status", status_text(shown, hosting)},
        {"help", shown.rounds ? host_rounds_help(*shown.rounds) : help(hosting)},
        {"findable", findable(hosting)},
        {"direct", !hosting.listed_at.empty()},
        {"listed_privately", listed_privately(hosting)},
        {"back_hint", std::string(failed(hosting) ? "Back to WormNET" : "Close the game")},
        {"hosting", true},
        {std::string(BOT_SHOWS), bot_shows(shown)},
        {"bot_on", hosting.bot_place == BotPlace::FREE},
        {"bot_help", std::string(bot_help(hosting.bot_place))},
        {"scheme_changes", changes},
        {"map_action", std::string(changes ? MAP_WINDOW_ACTION : "")},
        {"start_shows", start_shows(shown.rounds)},
        {"typed", std::string(hosting.typed)},
        {"ready_on", !players.empty() && players.front().host && players.front().ready},
        {"ready_takes", shown.rounds ? shown.rounds->ready_takes : takes_changes(hosting) && hosting.start.teams},
        {"ready_flash", false},
        {"start_on", start_on(shown, hosting)},
        {"start_line", start_line(shown, hosting, players)},
        {"asks_password", false},
        {"password", std::string()},
        {"password_time", std::string()},
        {"password_sent", false},
        {"country", std::string()},
    };
    values.merge(start_values(shown.rounds, players));
    return values;
}

// What back does in a game joined: on the password window, its CANCEL.
std::string_view join_back_hint(const LobbyJoin& join) {
    if (join.step == Step::ENDED) {
        return "Back to WormNET";
    }

    return join.password_asked ? "Cancel" : "Leave the game";
}

// The seconds left to give the password.
std::string password_time(const LobbyJoin& join) {
    if (!join.password_left_ms) {
        return {};
    }

    return std::format("{} s left", password_seconds(*join.password_left_ms));
}

// A game joined's: how the join stands, the player's Say and ready switch,
// and none of the host's own.
rmlui::PageValues side_values(const LobbyShown& shown, const LobbyJoin& join,
                              std::span<const wormnet::LobbyPlayer> players) {
    const bool ended = join.step == Step::ENDED;
    const auto own = std::ranges::find(players, join.nick, &wormnet::LobbyPlayer::nick);
    std::string line(join.start_pending ? "The host started, and waits for you to be ready" : "");
    if (shown.rounds) {
        line = joined_rounds_line(shown, *shown.rounds, join, players);
    }

    rmlui::PageValues values{
        {"count_note", ended || players.empty() ? std::string() : std::format("{} here", players.size())},
        {"dot", dot(join)},
        {"status", status_text(shown, join)},
        {"help", shown.rounds ? joined_rounds_help(*shown.rounds, players) : help(join)},
        {"findable", false},
        {"direct", false},
        {"listed_privately", false},
        {"back_hint", std::string(join_back_hint(join))},
        {"hosting", false},
        {std::string(BOT_SHOWS), false},
        {"bot_on", false},
        {"bot_help", std::string()},
        {"scheme_changes", false},
        {"map_action", std::string()},
        {"start_shows", false},
        {"typed", std::string(join.typed)},
        {"ready_on", own != players.end() && own->ready},
        {"ready_takes", join.ready_takes},
        {"ready_flash", join.start_pending},
        {"start_on", false},
        {"start_line", std::move(line)},
        {"asks_password", join.password_asked},
        {"password", std::string(join.password)},
        {"password_time", password_time(join)},
        {"password_sent", join.password_sent},
        {"country", std::string(join.country)},
    };
    values.merge(start_values(std::nullopt, players));
    return values;
}

}  // namespace

std::string lobby_team_id(std::size_t place) { return std::format("{}{}", TEAM_ID, place); }

bool open_team_control(std::string_view id) { return std::ranges::contains(OPEN_TEAM_CONTROLS, id); }

std::string hosted_error_text(wormnet::HostedError error, std::string_view server_message) {
    switch (error) {
    case wormnet::HostedError::NONE:
        break;
    case wormnet::HostedError::PORT_TAKEN:
        return "Another program has the game's port.";
    case wormnet::HostedError::LIST_PORT_TAKEN:
        return "Another program on this computer already answers the local network's game lists.";
    case wormnet::HostedError::PROXY_UNREACHABLE:
        return "Can't reach the WormNAT2 proxy.";
    case wormnet::HostedError::PROXY_REFUSED:
        return "The WormNAT2 proxy gave the game no port.";
    case wormnet::HostedError::PROXY_TIMED_OUT:
        return "The WormNAT2 proxy didn't answer in time.";
    case wormnet::HostedError::WORMNET_UNREACHABLE:
        return "Can't reach WormNET.";
    case wormnet::HostedError::WORMNET_REFUSED:
        // The server's own words, when it sent some.
        return server_message.empty() ? std::string("WormNET didn't list the game.") : std::string(server_message);
    case wormnet::HostedError::WORMNET_TIMED_OUT:
        return "WormNET didn't list the game in time.";
    case wormnet::HostedError::NO_ADDRESS:
        return "This computer has no address WormNET can list the game at.";
    }

    return {};
}

std::size_t lobby_team_rows(const LobbyShown& shown) {
    return std::min(shown.teams.size() + (can_add(shown) ? 1 : 0), protocol::lobby::TEAM_SLOTS);
}

rmlui::PageValues lobby_values(const LobbyShown& shown) {
    const std::vector<wormnet::LobbyPlayer> players = players_in(shown);
    rmlui::PageValues values{
        {"name", std::string(shown.name)},
        {"hosted_by", shown.room ? std::format(", hosted by {} in {}", shown.host, *shown.room)
                                 : std::format(", hosted by {}", shown.host)},
        {"rows", player_rows(shown, players, lobby_team_rows(shown))},
        {"local", !shown.room},
        {"room", std::string(shown.room.value_or(""))},
        {"team_note",
         shown.rounds ? wins_note(shown) : std::format("{} of {}", shown.teams.size(), protocol::lobby::TEAM_SLOTS)},
        {"left_places", team_places(shown, 0, players.size())},
        {"right_places", team_places(shown, COLUMN_PLACES, players.size())},
        {"chat_lines", chat_lines(shown.chat)},
        {"no_chat", shown.chat.empty()},
        {"say_length", std::to_string(protocol::lobby::CHAT_BOX_LENGTH)},
        {"map_name", map_name(shown)},
        {"match_left", match_left(lobby_team_rows(shown), players.size())},
        {"ready_up", bot_shows(shown) ? std::string(ADD_BOT_ROW) : last_player(players.size())},
        {"bot_up", last_player(players.size())},
        {"ready_shows", ready_shows(shown)},
        {"say_shows", say_shows(shown)},
        {"status_shows", !shown.rounds},
    };
    values.merge(
        std::visit([&shown, &players](const auto& side) { return side_values(shown, side, players); }, shown.side));
    values.merge(open_team_values(shown));
    values.merge(rounds_values(shown));
    values.merge(shown.scheme ? scheme_values(game::MatchScheme(shown.scheme->builtin, shown.scheme->modified,
                                                                shown.scheme->body))
                              : no_scheme_values());
    if (const LobbyHosting* hosting = host_side(shown);
        shown.scheme && hosting != nullptr && !hosting->scheme_name.empty()) {
        values["scheme_name"] = std::string(hosting->scheme_name);
    }

    return values;
}

std::expected<void, std::string> add_lobby_model(rmlui::UI& ui) {
    // No game: none to list.
    LobbyHosting closed;
    closed.status = wormnet::HostedStatus::CLOSED;
    LobbyShown none;
    none.side = closed;
    rmlui::PageValues values = lobby_values(none);
    values.emplace(ABOUT, std::string());
    values.emplace(LEAVE_ASKED, false);
    values.emplace(MAP_WINDOW, false);
    values.emplace(REMOVE_ASKED, false);
    values.emplace(REMOVE_TITLE, std::string());
    return ui.add_model(LOBBY_MODEL, values);
}

void show_lobby(rmlui::UI& ui, const LobbyShown& shown, rmlui::PageValues& values) {
    rmlui::PageValues now = lobby_values(shown);
    // A page closed with a row lit never heard the row lose the focus.
    if (values.empty()) {
        now.emplace(ABOUT, std::string());
    }

    for (const auto& [name, value] : now) {
        const auto before = values.find(name);
        if (before != values.end() && before->second == value) {
            continue;
        }

        if (const auto set = ui.set_value(LOBBY_MODEL, name, value); !set) {
            spdlog::error("the lobby page can't show {}: {}", name, set.error());
        }
    }

    ui.set_page_class(PLAYERS_CLASS, !std::get<rmlui::PageRows>(now.at("rows")).empty());
    values = std::move(now);
}

bool shows_add_bot(const rmlui::PageValues& values) {
    const auto shows = values.find(BOT_SHOWS);
    return shows != values.end() && std::get<bool>(shows->second);
}

void show_leave_question(rmlui::UI& ui, bool shown) {
    if (const auto set = ui.set_value(LOBBY_MODEL, LEAVE_ASKED, shown); !set) {
        spdlog::error("the lobby page can't show {}: {}", LEAVE_ASKED, set.error());
    }
}

void show_map_window(rmlui::UI& ui, bool shown) {
    if (const auto set = ui.set_value(LOBBY_MODEL, MAP_WINDOW, shown); !set) {
        spdlog::error("the lobby page can't show {}: {}", MAP_WINDOW, set.error());
    }
}

void show_remove_question(rmlui::UI& ui, std::optional<std::string_view> nick) {
    const std::string title = nick ? std::format("Remove {} from the game?", *nick) : std::string();
    for (const auto& [name, value] : {std::pair<std::string_view, rmlui::PageValue>{REMOVE_ASKED, nick.has_value()},
                                      std::pair<std::string_view, rmlui::PageValue>{REMOVE_TITLE, title}}) {
        if (const auto set = ui.set_value(LOBBY_MODEL, name, value); !set) {
            spdlog::error("the lobby page can't show {}: {}", name, set.error());
        }
    }
}

std::optional<std::string> player_asked_away(std::string_view action) { return field_text(action, ASK_REMOVE_ACTION); }

std::optional<std::string> line_typed(std::string_view action) { return field_text(action, TYPED_ACTION); }

std::optional<std::string> line_sent(std::string_view action) { return field_text(action, SENT_ACTION); }

std::optional<PasswordAction> password_action(std::string_view action) {
    if (auto typed = field_text(action, PASSWORD_TYPED_ACTION)) {
        return PasswordAction{.typed = std::move(typed), .join = false};
    }

    if (auto sent = field_text(action, PASSWORD_SENT_ACTION)) {
        return PasswordAction{.typed = std::move(sent), .join = true};
    }

    if (action == JOIN_ACTION) {
        return PasswordAction{.typed = std::nullopt, .join = true};
    }

    return std::nullopt;
}

std::int64_t password_seconds(std::int64_t left_ms) { return (left_ms + MS_A_SECOND - 1) / MS_A_SECOND; }

std::optional<std::size_t> team_taken_back(std::string_view action) {
    if (!action.starts_with(TAKE_BACK_ACTION)) {
        return std::nullopt;
    }

    const std::string_view number = action.substr(TAKE_BACK_ACTION.size());
    std::size_t slot = 0;
    const auto [end, error] = std::from_chars(number.data(), number.data() + number.size(), slot);
    if (error != std::errc() || end != number.data() + number.size() || number.empty()) {
        return std::nullopt;
    }

    return slot;
}

std::optional<TeamStep> lobby_team_step(std::string_view action) {
    if (!action.starts_with(LOBBY_ACTION)) {
        return std::nullopt;
    }

    return team_step(action.substr(LOBBY_ACTION.size()));
}

std::optional<SchemeStep> lobby_scheme_step(std::string_view action) {
    if (!action.starts_with(LOBBY_ACTION)) {
        return std::nullopt;
    }

    return scheme_step(action.substr(LOBBY_ACTION.size()));
}

}  // namespace wh::app

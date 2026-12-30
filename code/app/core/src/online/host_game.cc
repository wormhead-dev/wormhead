// SPDX-License-Identifier: GPL-3.0-or-later
#include <online/host_game.hh>

#include <bots/bot_place.hh>
#include <online/lobby_start.hh>
#include <online/refusal_text.hh>
#include <pages/host_game_page.hh>
#include <pages/lobby_page.hh>
#include <screens/menu_screen.hh>

#include <wh/assets/game_files/team.hh>
#include <wh/assets/game_files/wormhead_rules.hh>
#include <wh/assets/maps/map.hh>
#include <wh/filesystem/game_folder.hh>
#include <wh/game/rounds/online_round.hh>
#include <wh/game/schemes/match_scheme.hh>
#include <wh/match_setup/live_request.hh>
#include <wh/match_setup/quick_options.hh>
#include <wh/match_setup/wormhead_rules.hh>
#include <wh/network/endpoint.hh>
#include <wh/protocol/lobby/host.hh>
#include <wh/protocol/lobby/messages.hh>
#include <wh/protocol/lobby/round_over.hh>
#include <wh/protocol/wormnet/host_address.hh>
#include <wh/sdl/random.hh>

#include <spdlog/spdlog.h>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <format>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace wh::app {

namespace {

// The name a game is offered, after the player's own.
constexpr std::string_view NAMELESS_PLAYER = "Worm";

// `text` without the spaces at its ends.
std::string_view trimmed(std::string_view text) {
    const std::size_t first = text.find_first_not_of(' ');
    if (first == std::string_view::npos) {
        return {};
    }

    return text.substr(first, text.find_last_not_of(' ') + 1 - first);
}

// The room `place` is, none on the local network.
std::optional<std::string_view> room_of(const HostPlace& place) {
    return place.room ? std::optional<std::string_view>(*place.room) : std::nullopt;
}

// Whether `lobby`'s teams take the host's changes: its lobby is open and
// the game hasn't started.
bool teams_change(const wormnet::HostedLobby* lobby) {
    const protocol::lobby::Host* host = lobby != nullptr ? lobby->lobby() : nullptr;
    return host != nullptr && host->stage() == protocol::lobby::HostStage::LOBBY;
}

// The seed WA.exe picks as a map of the library is set: from the machine's
// `random` bits by the map's table in the game in `game_folder`. None for a map
// file, which has no table.
std::optional<std::uint32_t> picked_seed(const protocol::lobby::HostedMap& map,
                                         const std::filesystem::path& game_folder, std::uint32_t random) {
    if (!map.named) {
        return std::nullopt;
    }

    return match_setup::named_map_seed(filesystem::GameFolder(game_folder), protocol::lobby::map_text(*map.named),
                                       random);
}

std::string offered_name(std::string_view player) {
    const std::string_view name = trimmed(player);
    return std::format("{}'s game", name.empty() ? NAMELESS_PLAYER : name);
}

// The lobby option opcode for each of the six quick options.
protocol::lobby::Opcode option_opcode(match_setup::QuickOption option) {
    switch (option) {
    case match_setup::QuickOption::TURN_TIME:
        return protocol::lobby::Opcode::TURN_TIME;
    case match_setup::QuickOption::ROUND_TIME:
        return protocol::lobby::Opcode::ROUND_TIME;
    case match_setup::QuickOption::WINS:
        return protocol::lobby::Opcode::NUMBER_OF_WINS;
    case match_setup::QuickOption::WORM_SELECT:
        return protocol::lobby::Opcode::WORM_SELECT;
    case match_setup::QuickOption::WORM_ENERGY:
        return protocol::lobby::Opcode::WORM_ENERGY;
    default:  // match_setup::QuickOption::PLACING_WORMS
        return protocol::lobby::Opcode::WORM_PLACEMENT;
    }
}

// `scheme` packed for the lobby protocol. `oldest_version` stays at its
// default (-7) until wh-assets computes the oldest logic version a scheme
// needs, matching how HostGame::open() has sent the initial scheme.
protocol::lobby::HostedScheme hosted_scheme(const game::MatchScheme& scheme) {
    protocol::lobby::HostedScheme hosted{
        .builtin = scheme.builtin(),
        .modified = scheme.builtin() >= 0 && scheme.quick_options_stepped(),
        .body = {},
    };
    std::ranges::copy(scheme.bytes(), hosted.body.begin());
    return hosted;
}

// Returns `scheme` with `rules` replaced while preserving its file identity
// or built-in/stepped flags so lobby scheme stepping keeps its place.
game::MatchScheme with_wormhead_rules(const game::MatchScheme& scheme, const assets::WormheadRules& rules) {
    if (scheme.file()) {
        return game::MatchScheme::from_file(*scheme.file(), scheme.bytes(), rules);
    }

    return game::MatchScheme(scheme.builtin(), scheme.quick_options_stepped(), scheme.bytes(), rules);
}

// Returns `scheme` with any WORMHEAD rules cleared while preserving its file
// identity or built-in/stepped flags so lobby scheme stepping keeps its place.
game::MatchScheme without_wormhead_rules(const game::MatchScheme& scheme) { return with_wormhead_rules(scheme, {}); }

bool same_hosted_scheme(const protocol::lobby::HostedScheme& left, const protocol::lobby::HostedScheme& right) {
    return left.builtin == right.builtin && left.modified == right.modified && left.body == right.body &&
           left.oldest_version == right.oldest_version;
}

Toast::Words unplayable_rules_notice(std::string_view scheme_name) {
    return Toast::Words{.heading = "WORMHEAD rules aren't playable yet",
                        .name = std::string(scheme_name),
                        .reason = "Only Standard mode with Sequential or Simultaneous turns can be played online yet."};
}

// Encodes `rules` for a WORMHEAD lobby when this build can play them; nullopt
// otherwise.
std::optional<std::vector<std::uint8_t>> playable_rules_block(const assets::WormheadRules& rules) {
    const auto encoded = assets::write_wormhead_rules(rules);
    if (!encoded) {
        spdlog::error("couldn't encode the game's WORMHEAD rules (problem {})", std::to_underlying(encoded.error()));
        return std::nullopt;
    }

    if (!match_setup::plays_wormhead_rules(*encoded)) {
        return std::nullopt;
    }

    return *encoded;
}

// The WORMHEAD rules block for a hosted game: empty in WA compatibility mode
// so the lobby stays byte-identical WA 3.8.1 on the wire.
std::optional<std::vector<std::uint8_t>> host_rules_block(bool wormhead_rules) {
    if (!wormhead_rules) {
        return std::vector<std::uint8_t>{};
    }

    const auto encoded = playable_rules_block(assets::WormheadRules{});
    if (!encoded) {
        spdlog::error("the selected WORMHEAD rules can't be played by this version");
    }

    return encoded;
}

}  // namespace

HostGame::HostGame(HostingOptions&& hosting, bool wormnat2)
    : hosting_(std::move(hosting))
    , schemes_(std::make_unique<GameSchemes>())
    , wormnat2_(wormnat2) {}

void HostGame::choose_place(const HostPlace& place, std::string_view player, rmlui::UI& ui) {
    place_ = place;
    name_field_ = typed_name_.value_or(offered_name(player));
    show_choices(ui);
}

void HostGame::type_name(std::string_view name) {
    name_field_ = name;
    // A blank field offers the player's name again.
    const std::string_view kept = trimmed(name);
    typed_name_ = kept.empty() ? std::nullopt : std::optional<std::string>(kept);
}

void HostGame::type_password(std::string_view password) { password_ = password; }

void HostGame::choose_wormnat2(bool wormnat2, rmlui::UI& ui) {
    wormnat2_ = wormnat2;
    show_choices(ui);
}

void HostGame::choose_rules(bool wormhead_rules, rmlui::UI& ui) {
    wormhead_rules_ = wormhead_rules;
    show_choices(ui);
}

void HostGame::cancel(rmlui::UI& ui) {
    if (!opening()) {
        return;
    }

    close();
    show_choices(ui);
}

void HostGame::open(std::string_view player, const std::filesystem::path& game_folder,
                    const assets::BuiltinSchemes& builtins, std::uint32_t random, rmlui::UI& ui) {
    const std::optional<std::vector<std::uint8_t>> rules = host_rules_block(wormhead_rules_);
    if (!rules) {
        return;
    }

    if (lobby_) {
        close();
    }

    name_ = typed_name_.value_or(offered_name(player));
    wormnet::HostedLobbyOptions options;
    options.game = {.name = name_,
                    .player = std::string(player),
                    .password = false,
                    .game_at = hosting_.game_at,
                    .local = std::nullopt,
                    .wormnet = std::nullopt};
    if (place_.room) {
        // Hosted directly, the game is listed at this machine's address.
        const auto proxy = wormnet::WormnatProxy{.host = hosting_.proxy, .port = hosting_.proxy_port};
        options.game.wormnet = wormnet::HostedOnWormnet{.host = hosting_.server,
                                                        .port = hosting_.server_port,
                                                        .proxy = wormnat2_ ? std::optional(proxy) : std::nullopt,
                                                        .address = wormnat2_ ? std::string() : own_address(),
                                                        .channel = *place_.room,
                                                        .country = hosting_.country};
    } else {
        options.game.local =
            wormnet::HostedLocally{.answer_at = hosting_.local_answer_at, .announce_at = hosting_.local_announce_at};
    }
    schemes_->use(builtins);
    bots_.use(game_folder, builtins);
    options.lobby = lobby_start(*schemes_, sdl::random_bits());
    scheme_ = game::MatchScheme(options.lobby.scheme.builtin, options.lobby.scheme.modified, options.lobby.scheme.body);
    scheme_notice_.reset();
    map_seed_ = picked_seed(options.lobby.map, game_folder, random);
    // A new game has no map file made yet: WORMHEAD keeps no
    // data\current.thm from one game to the next.
    own_map_.reset();
    most_players_ = options.lobby.max_players;
    // An empty field asks no password.
    lobby_password_ = password_.empty() ? std::nullopt : std::optional(password_);
    options.lobby.password = lobby_password_;
    options.lobby.wormhead_rules = *rules;
    const std::string_view rules_note = wormhead_rules_ ? std::string_view(", WORMHEAD rules") : std::string_view{};
    spdlog::info("the game {} opens {}{}{}", name_, where(), place_.room && !wormnat2_ ? ", hosted directly" : "",
                 rules_note);
    lobby_ = std::make_unique<wormnet::HostedLobby>(std::move(options), *schemes_, static_cast<std::int64_t>(now_ms_));
    lobby_wormhead_ = !rules->empty();
    open_told_ = false;
    failure_told_ = false;
    line_.clear();
    open_team_.reset();
    shown_.clear();
    show_choices(ui);
    if (lobby_->game().status() == wormnet::HostedStatus::OPEN) {
        show(ui);
    }
}

void HostGame::type_line(std::string_view line) { line_ = line; }

void HostGame::say_line(std::string_view line, rmlui::UI& ui) {
    line_.clear();
    if (!lobby_) {
        return;
    }

    lobby_->say(line);
    show(ui);
}

std::vector<wormnet::LobbyTeamRow> HostGame::teams() const {
    return lobby_ ? lobby_->teams() : std::vector<wormnet::LobbyTeamRow>();
}

std::optional<std::size_t> HostGame::bring_team(std::size_t place, const assets::Team& team, rmlui::UI& ui) {
    const std::optional<std::size_t> brought =
        lobby_ ? lobby_->bring_team(place, assets::loaded_team(team)) : std::nullopt;
    if (!brought) {
        spdlog::debug("the game {} takes no team from place {} of the team file", name_, place);
        return std::nullopt;
    }

    show(ui);
    spdlog::info("the team {} goes into the game {}", lobby_->teams().at(*brought).name, name_);
    return brought;
}

std::optional<std::string> HostGame::open_team(std::size_t slot, rmlui::UI& ui) {
    if (!teams_change(lobby_.get())) {
        return std::nullopt;
    }

    const std::vector<wormnet::LobbyTeamRow> teams = this->teams();
    const auto pressed = std::ranges::find(teams, slot, &wormnet::LobbyTeamRow::slot);
    if (pressed == teams.end()) {
        return std::nullopt;
    }

    // A press on the open team's row puts its controls away.
    const bool was_open = open_team_ == pressed->name;
    open_team_ = was_open ? std::nullopt : std::optional(pressed->name);
    show(ui);
    return was_open ? std::nullopt : std::optional(std::string(OPEN_TEAM_COLOUR_ID));
}

void HostGame::step_colour(std::int32_t step, rmlui::UI& ui) {
    if (const auto open = opened_team(); open && lobby_->step_colour(open->slot, step)) {
        show(ui);
    }
}

void HostGame::step_worms(std::int32_t step, rmlui::UI& ui) {
    if (const auto open = opened_team(); open && lobby_->step_worms(open->slot, step)) {
        show(ui);
    }
}

void HostGame::step_handicap(std::int32_t step, rmlui::UI& ui) {
    if (const auto open = opened_team(); open && lobby_->step_handicap(open->slot, step)) {
        show(ui);
    }
}

std::optional<std::string> HostGame::take_out_team(rmlui::UI& ui) {
    const auto open = opened_team();
    if (!open || !lobby_->take_out_team(open->slot)) {
        return std::nullopt;
    }

    spdlog::info("the team {} leaves the game {}", open->name, name_);
    open_team_.reset();
    show(ui);
    return lobby_team_id(open->place);
}

std::vector<std::string> HostGame::removable_players() const {
    std::vector<std::string> nicks;
    if (!teams_change(lobby_.get())) {
        return nicks;
    }

    for (const wormnet::LobbyPlayer& player : lobby_->players()) {
        if (!player.host) {
            nicks.push_back(player.nick);
        }
    }

    return nicks;
}

void HostGame::remove_player(std::string_view nick, rmlui::UI& ui) {
    if (!lobby_ || !lobby_->kick(nick)) {
        return;
    }

    spdlog::info("{} is sent away from the game {}", nick, name_);
    show(ui);
}

std::optional<HostGame::OpenTeam> HostGame::opened_team() const {
    // Once the game started, no team changes, so none shows its controls.
    if (!open_team_ || !teams_change(lobby_.get())) {
        return std::nullopt;
    }

    const std::vector<wormnet::LobbyTeamRow> teams = lobby_->teams();
    const auto open = std::ranges::find(teams, *open_team_, &wormnet::LobbyTeamRow::name);
    if (open == teams.end()) {
        return std::nullopt;
    }

    return OpenTeam{.name = open->name, .slot = open->slot, .place = static_cast<std::size_t>(open - teams.begin())};
}

void HostGame::add_bot(std::uint32_t random, rmlui::UI& ui) {
    if (bot_place() != BotPlace::FREE) {
        return;
    }

    const std::string nick = bots_.add(*lobby_, std::optional(lobby_password_), random, now_ms_);
    spdlog::info("the bot {} joins the game {}", nick, name_);
    show(ui);
}

void HostGame::press_ready(rmlui::UI& ui) {
    if (lobby_ && lobby_->press_ready()) {
        show(ui);
    }
}

std::vector<std::string> HostGame::step_scheme(const assets::BuiltinSchemes& builtins, match_setup::StepWay way,
                                               std::span<const game::UserScheme> files, rmlui::UI& ui) {
    protocol::lobby::Host* const host = teams_change(lobby_.get()) ? lobby_->lobby() : nullptr;
    if (host == nullptr) {
        return {};
    }

    scheme_notice_.reset();
    game::MatchScheme next = scheme_;
    std::vector<std::string> passed = next.step(builtins, way, files);
    if (!wormhead_lobby()) {
        const bool dropped_rules = next.has_wormhead_rules();
        if (dropped_rules) {
            next = without_wormhead_rules(next);
        }

        if (!host->set_scheme(hosted_scheme(next))) {
            return {};
        }

        scheme_ = std::move(next);
        spdlog::info("the game {} plays by the scheme {}", name_, scheme_.name());
        if (dropped_rules) {
            const std::string scheme_name = scheme_.name();
            spdlog::warn("the game {} ignores WORMHEAD rules from the scheme {}", name_, scheme_name);
            scheme_notice_ = Toast::Words{.heading = "WORMHEAD rules aren't used",
                                          .name = scheme_name,
                                          .reason = "This lobby uses only the scheme's WA rules for now."};
        }

        show(ui);
        return passed;
    }

    std::optional<std::vector<std::uint8_t>> rules = playable_rules_block(next.wormhead_rules());
    bool unplayable = false;
    if (!rules) {
        unplayable = true;
        next = with_wormhead_rules(next, scheme_.wormhead_rules());
        rules = playable_rules_block(next.wormhead_rules());
        if (!rules) {
            return {};
        }
    }

    if (!host->set_scheme_with_rules(hosted_scheme(next), *rules)) {
        return {};
    }

    scheme_ = std::move(next);
    spdlog::info("the game {} plays by the scheme {}", name_, scheme_.name());
    if (unplayable) {
        const std::string scheme_name = scheme_.name();
        spdlog::warn("the game {} keeps its previous WORMHEAD rules: {} can't be played online yet", name_,
                     scheme_name);
        scheme_notice_ = unplayable_rules_notice(scheme_name);
    }

    show(ui);
    return passed;
}

std::optional<Toast::Words> HostGame::take_scheme_notice() { return std::exchange(scheme_notice_, std::nullopt); }

void HostGame::step_quick_option(match_setup::QuickOption option, match_setup::StepWay way, rmlui::UI& ui) {
    protocol::lobby::Host* const host = teams_change(lobby_.get()) ? lobby_->lobby() : nullptr;
    if (host == nullptr) {
        return;
    }

    game::MatchScheme next = scheme_;
    next.step_quick_option(option, way, match_setup::StepEnds::WRAP);
    // `oldest_version` is left unchanged until wh-assets computes the oldest
    // logic version a scheme needs (see hosted_scheme()).
    if (!host->set_option(option_opcode(option), next.quick_option(option))) {
        return;
    }

    scheme_ = std::move(next);
    show(ui);
}

void HostGame::set_scheme(const game::MatchScheme& scheme, rmlui::UI& ui) {
    protocol::lobby::Host* const host = teams_change(lobby_.get()) ? lobby_->lobby() : nullptr;
    if (host == nullptr) {
        return;
    }

    scheme_notice_.reset();
    if (!wormhead_lobby()) {
        game::MatchScheme next = scheme.has_wormhead_rules() ? without_wormhead_rules(scheme) : scheme;
        if (!host->set_scheme(hosted_scheme(next))) {
            return;
        }

        scheme_ = std::move(next);
        show(ui);
        return;
    }

    const std::optional<std::vector<std::uint8_t>> rules = playable_rules_block(scheme.wormhead_rules());
    if (!rules) {
        const std::string scheme_name = scheme.name();
        spdlog::warn("the game {} keeps its previous WORMHEAD rules: {} can't be played online yet", name_,
                     scheme_name);
        scheme_notice_ = unplayable_rules_notice(scheme_name);
        show(ui);
        return;
    }

    // New rules with the scheme the lobby has go alone.
    const protocol::lobby::HostedScheme hosted = hosted_scheme(scheme);
    const bool rules_alone = *rules != host->wormhead_rules() && same_hosted_scheme(host->scheme(), hosted);
    if (!(rules_alone ? lobby_->set_wormhead_rules(*rules) : host->set_scheme_with_rules(hosted, *rules))) {
        return;
    }

    scheme_ = scheme;
    show(ui);
}

void HostGame::choose_library_map(const game::LibraryMap& map, rmlui::UI& ui) {
    protocol::lobby::Host* const host = teams_change(lobby_.get()) ? lobby_->lobby() : nullptr;
    if (host == nullptr) {
        return;
    }

    host->set_map(hosted_library_map(map.name));
    map_seed_ = map.seed;
    // The host's own map stays the last one it made, as WA.exe's named pick
    // leaves data\current.thm alone.
    spdlog::info("the game {} plays on the library's {}", name_, map.name);
    show(ui);
}

void HostGame::choose_own_map(const game::MapFile& map, std::optional<std::uint32_t> rolling_seed, rmlui::UI& ui) {
    protocol::lobby::Host* const host = teams_change(lobby_.get()) ? lobby_->lobby() : nullptr;
    if (host == nullptr) {
        return;
    }

    // WA.exe's host reads the file back for the version. One that doesn't read,
    // as the game refuses its header, is not sent.
    const auto read = assets::read_thm(map.thm);
    if (!read) {
        spdlog::warn("the game {} keeps its map: the host's own doesn't read as a map file", name_);
        return;
    }

    const std::int32_t oldest = assets::oldest_map_version(*read);
    host->set_map(
        protocol::lobby::HostedMap{.named = std::nullopt, .file = map.thm, .oldest_version = oldest, .fallback = {}});
    if (read->type == assets::ThmType::PNG) {
        spdlog::info("the game {} plays on the host's own picture map, for logic version {} and up", name_, oldest);
    } else {
        spdlog::info("the game {} plays on the host's own map seeded with {}, for logic version {} and up", name_,
                     read->header.seed, oldest);
    }
    // The Map editor leaves the rolling seed as it was.
    if (rolling_seed) {
        map_seed_ = rolling_seed;
    }

    own_map_ = map;
    show(ui);
}

std::string HostGame::map_name() const { return lobby_ ? lobby_->map_name() : std::string(); }

void HostGame::start(const std::filesystem::path& game_folder, std::uint32_t random, rmlui::UI& ui) {
    if (!lobby_) {
        return;
    }

    // Between rounds, START is the end screen's start of the next round,
    // and the match-over screen's back to the lobby.
    switch (lobby_->stage()) {
    case protocol::lobby::HostStage::END_SCREEN:
        if (lobby_->start_next_round()) {
            spdlog::info("the game {} starts round {}", name_, lobby_->played_rounds().count + 1);
            show(ui);
        }
        return;
    case protocol::lobby::HostStage::MATCH_OVER:
        back_to_lobby(game_folder, random, ui);
        return;
    case protocol::lobby::HostStage::LOBBY:
    case protocol::lobby::HostStage::PLAYING:
    case protocol::lobby::HostStage::ENDED:
        break;
    }

    // Only an open lobby can start.
    const protocol::lobby::Host* const host = lobby_->lobby();
    if (host == nullptr || !lobby_->start_state().startable) {
        return;
    }

    // A map of the library has the seed picked as it was set, and a new
    // random map the rolling seed it left; another map file takes the
    // random bits.
    const std::uint32_t seed = map_seed_.value_or(random);
    if (lobby_->start(seed)) {
        map_seed_.reset();
        spdlog::info("the game {} starts", name_);
        show(ui);
    }
}

void HostGame::back_to_lobby(const std::filesystem::path& game_folder, std::uint32_t random, rmlui::UI& ui) {
    if (!lobby_ || !lobby_->back_to_lobby()) {
        return;
    }

    // The lobby's map plays again, on a seed of its own.
    if (const protocol::lobby::Host* const host = lobby_->lobby(); host != nullptr) {
        map_seed_ = picked_seed(host->map(), game_folder, random);
    }

    spdlog::info("the game {} goes back to the lobby", name_);
    // The end screen's Back to the lobby goes with the end screen: START
    // takes the focus.
    const bool back_lit = MenuScreen::focused(ui) == BACK_TO_LOBBY_ID;
    show(ui);
    if (back_lit) {
        ui.refresh();
        if (!MenuScreen::focus(ui, START_ID)) {
            spdlog::warn("the lobby's START takes no focus");
        }
    }
}

std::optional<Toast::Words> HostGame::follow(rmlui::UI& ui, bool kept, std::uint64_t now_ms) {
    now_ms_ = now_ms;
    const auto now = static_cast<std::int64_t>(now_ms);
    if (lobby_ && lobby_->game().status() == wormnet::HostedStatus::FAILED) {
        std::optional<Toast::Words> said = fail_toast();
        lobby_wormhead_ = false;
        if (lobby_->game().telling_wormnet()) {
            closing_.push_back(std::move(lobby_));
        } else {
            lobby_.reset();
        }
        show_choices(ui);
        return said;
    }

    if (lobby_ && !kept) {
        close();
        show_choices(ui);
    }

    for (const std::unique_ptr<wormnet::HostedLobby>& closing : closing_) {
        closing->update(now);
    }
    std::erase_if(closing_, [](const std::unique_ptr<wormnet::HostedLobby>& closing) {
        return !closing->game().telling_wormnet();
    });

    if (!lobby_) {
        return std::nullopt;
    }

    lobby_->update(now);
    bots_.follow(*lobby_, now_ms);
    const wormnet::HostedGame& game = lobby_->game();
    if (game.status() == wormnet::HostedStatus::FAILED) {
        std::optional<Toast::Words> said = fail_toast();
        lobby_wormhead_ = false;
        if (game.telling_wormnet()) {
            closing_.push_back(std::move(lobby_));
        } else {
            lobby_.reset();
        }
        show_choices(ui);
        return said;
    }

    if (game.opening()) {
        if (opening_shown_ != game.status()) {
            show_choices(ui);
        }
        return std::nullopt;
    }

    if (opening_shown_.has_value()) {
        show_choices(ui);
    }

    // While a round plays, its page is set aside: round_played() shows it
    // again.
    if (round() == nullptr) {
        show(ui);
    }

    std::optional<Toast::Words> said = tell_refused();
    // A game on the local network alone is open from the frame it is hosted.
    if (game.status() == wormnet::HostedStatus::OPEN && !std::exchange(open_told_, true)) {
        const std::string_view address = game.listed_address();
        spdlog::info("the game {} is open {}{}{}", name_, where(), address.empty() ? "" : " at ", address);
        if (const std::optional<std::uint16_t> proxy_port = game.proxy_port()) {
            spdlog::info("the game {} uses WormNAT2 port {} (id {})", name_, *proxy_port, game.game_id());
        }
        if (place_.room && !game.wormnet_joined_channel()) {
            spdlog::warn(
                "the game {} was listed in {} without joining its IRC channel; other players may not see it on WormNET",
                name_, *place_.room);
            said = Toast::Words{.heading = "Your game may not be listed",
                                .name = name_,
                                .reason = "Couldn't join the WormNET channel before listing it."};
        }
    }

    return said;
}

std::optional<Toast::Words> HostGame::round_played(const game::OnlineRoundEnd& end, rmlui::UI& ui) {
    if (round() == nullptr) {
        return std::nullopt;
    }

    lobby_->round_played(end.over, end.rolling_seed, static_cast<std::int64_t>(now_ms_));
    if (end.over.end != protocol::lobby::RoundEnd::UNFINISHED) {
        spdlog::info("a round of the game {} is played", name_);
        show(ui);
        return std::nullopt;
    }

    spdlog::info("a round of the game {} didn't end", name_);
    close();
    return Toast::Words{.heading = "Your game closed", .name = name_, .reason = "The match ended."};
}

std::optional<Toast::Words> HostGame::round_refused(std::string&& reason, rmlui::UI& ui) {
    std::optional<Toast::Words> said = round_played({}, ui);
    if (said) {
        spdlog::info("the game {} closed as its round couldn't be played: {}", name_, reason);
        said->reason = std::move(reason);
    }

    return said;
}

std::optional<Toast::Words> HostGame::tell_refused() {
    std::optional<Toast::Words> said;
    const std::vector<wormnet::LobbyRefusal> refusals = lobby_->take_refused();
    if (refusals.empty()) {
        return said;
    }

    // A lobby that turned players away is open: its host's row is there.
    const std::string host = lobby_->players().front().nick;
    for (const wormnet::LobbyRefusal& refused : refusals) {
        const std::string reason = refusal_text(refused, host, place_.room.has_value());
        spdlog::info("{} at {} couldn't join the game {}: {}", refused.nick.empty() ? "a player" : refused.nick,
                     refused.address, name_, reason);
        said = Toast::Words{.heading = "A player couldn't join",
                            .name = refused.nick.empty() ? refused.address : refused.nick,
                            .reason = reason};
    }

    return said;
}

bool HostGame::between_rounds() const {
    const protocol::lobby::HostStage stage = lobby_ ? lobby_->stage() : protocol::lobby::HostStage::LOBBY;
    return stage == protocol::lobby::HostStage::END_SCREEN || stage == protocol::lobby::HostStage::MATCH_OVER;
}

bool HostGame::opening() const { return lobby_ && lobby_->game().opening(); }

bool HostGame::opened() const { return lobby_ && lobby_->game().status() == wormnet::HostedStatus::OPEN; }

bool HostGame::wormhead_lobby() const {
    if (!lobby_ || !lobby_wormhead_) {
        return false;
    }

    // HostedGame transitions from OPEN to STARTED on the first start() and
    // stays STARTED after back_to_lobby() so the game remains off the lists.
    const wormnet::HostedStatus status = lobby_->game().status();
    return status == wormnet::HostedStatus::OPEN || status == wormnet::HostedStatus::STARTED;
}

std::optional<Toast::Words> HostGame::fail_toast() {
    if (std::exchange(failure_told_, true)) {
        return std::nullopt;
    }

    const wormnet::HostedGame& game = lobby_->game();
    const std::string reason = hosted_error_text(game.error(), game.server_message());
    spdlog::warn("the game {} didn't open: {}", name_, reason);
    return Toast::Words{.heading = "Your game didn't open", .name = name_, .reason = reason};
}

void HostGame::show(rmlui::UI& ui) {
    const wormnet::HostedGame& game = lobby_->game();
    const std::vector<wormnet::LobbyPlayer> players = lobby_->players();
    const std::vector<wormnet::LobbyTeamRow> teams = lobby_->teams();
    const std::vector<wormnet::LobbyChatLine> chat = lobby_->chat();
    const std::string map = lobby_->map_name();
    const bool can_add = teams_change(lobby_.get());
    // A team gone from the lobby shows its controls no more.
    const std::optional<OpenTeam> open = opened_team();
    const bool open_team_left = open_team_.has_value() && !open;
    if (open) {
        open_place_ = open->place;
    } else {
        open_team_.reset();
    }

    const protocol::lobby::HostStage stage = lobby_->stage();
    std::optional<LobbyRounds> rounds;
    if (between_rounds()) {
        rounds = LobbyRounds{.match_over = stage == protocol::lobby::HostStage::MATCH_OVER,
                             .played = lobby_->played_rounds(),
                             .can_go_back = lobby_->can_go_back_to_lobby(),
                             .too_old = lobby_->too_old_to_go_back(),
                             .ready_takes = lobby_->ready_takes(),
                             .can_start = lobby_->can_start_next_round(),
                             .next_round_shows = lobby_->next_round_shows()};
    }

    const std::string scheme_name = scheme_.name();
    const LobbyShown shown{.name = name_,
                           .room = room_of(place_),
                           .host = game.nick(),
                           .players = players,
                           .teams = teams,
                           .can_add = can_add,
                           .chat = chat,
                           .scheme = lobby_->scheme(),
                           .map = map,
                           .side = LobbyHosting{.status = game.status(),
                                                .error = game.error(),
                                                .server_message = game.server_message(),
                                                .proxy_lost = game.proxy_lost(),
                                                .listed_at = game.listed_address(),
                                                .most_players = most_players_,
                                                .open_team = open ? std::optional(open->place) : std::nullopt,
                                                .typed = line_,
                                                .start = lobby_->start_state(),
                                                .stage = stage,
                                                .scheme_name = scheme_name,
                                                .bot_place = bot_place(),
                                                .bots = bots_.any()},
                           .rounds = rounds};
    const bool bot_row_showed = shows_add_bot(shown_);
    show_lobby(ui, shown, shown_);
    // Add a bot goes as the lobby does, lit or not: the ready switch under it
    // takes the focus.
    if (bot_row_showed && !shows_add_bot(shown_) && MenuScreen::focused(ui) == ADD_BOT_ID) {
        ui.refresh();
        if (!MenuScreen::focus(ui, READY_ID)) {
            spdlog::warn("the lobby's ready switch takes no focus");
        }
    }

    // On an end screen with too few sides left for the next round, the
    // host's ready switch and START go: Back to the lobby takes the focus.
    const std::string lit = MenuScreen::focused(ui);
    if (rounds && !rounds->match_over && !rounds->next_round_shows && (lit == READY_ID || lit == START_ID)) {
        ui.refresh();
        if (!MenuScreen::focus(ui, BACK_TO_LOBBY_ID)) {
            spdlog::warn("the lobby's Back to the lobby takes no focus");
        }
    }

    // Its player took it back, or left, while one of its controls was lit:
    // the place it left takes the focus, or the last row.
    const std::size_t rows = lobby_team_rows(shown);
    if (open_team_left && rows > 0 && open_team_control(MenuScreen::focused(ui))) {
        ui.refresh();
        if (!MenuScreen::focus(ui, lobby_team_id(std::min(open_place_, rows - 1)))) {
            spdlog::warn("the lobby's row of a team gone takes no focus");
        }
    }
}

BotPlace HostGame::bot_place() const {
    if (!wormhead_lobby() || lobby_->stage() != protocol::lobby::HostStage::LOBBY) {
        return BotPlace::NONE;
    }

    return bots_.place(*lobby_, most_players_);
}

void HostGame::show_choices(rmlui::UI& ui) {
    const std::optional<wormnet::HostedStatus> status =
        opening() ? std::optional(lobby_->game().status()) : std::nullopt;
    opening_shown_ = status;
    show_host_game(ui,
                   {.room = room_of(place_),
                    .name = name_field_,
                    .password = password_,
                    .wormnat2 = wormnat2_,
                    .port = hosting_.game_at.port,
                    .wormhead_rules = wormhead_rules_,
                    .opening = status ? std::optional(HostOpening{.name = name_, .status = *status}) : std::nullopt});
}

std::string HostGame::own_address() const {
    if (!hosting_.own_addresses || !hosting_.own_addresses->done()) {
        return {};
    }

    const std::optional<std::uint32_t> own = protocol::wormnet::hosting_address(hosting_.own_addresses->addresses());
    return own ? network::address_text(*own) : std::string();
}

std::string HostGame::where() const {
    return place_.room ? std::format("in {}", *place_.room) : std::string("on the local network");
}

void HostGame::close() {
    spdlog::info("the game {} closes", name_);
    scheme_notice_.reset();
    lobby_wormhead_ = false;
    bots_.clear();
    lobby_->close();
    closing_.push_back(std::move(lobby_));
}

}  // namespace wh::app

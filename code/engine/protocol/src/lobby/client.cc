// SPDX-License-Identifier: GPL-3.0-or-later
// The join dialog, the client lobby and the screens after a round (the end
// screen and the match-over screen) as one machine.
#include <wh/protocol/lobby/client.hh>

#include <wh/protocol/bytes.hh>

#include <algorithm>
#include <iterator>
#include <limits>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace wh::protocol::lobby {

namespace {

// The join dialog refuses a message under 2 bytes; a CD challenge is 84.
constexpr std::size_t CHALLENGE_SIZE = 84;

// A logic version below 59 takes the host's from its blob.
constexpr std::int32_t OLDEST_VERSION = 59;
// Under these host versions the client clears its ready flag itself.
constexpr std::int32_t READY_KEPT_ON_LEAVE_VERSION = 92;
constexpr std::int32_t READY_KEPT_ON_MAP_VERSION = 121;
// From this version a nick must use the allowed characters.
constexpr std::int32_t NICK_CHECK_VERSION = 121;
// From this version a team owned by the host has a negative owner.
constexpr std::int32_t HOST_TEAM_VERSION = 476;
constexpr std::int32_t LOWEST_HOST_TEAM_OWNER = -100;
// From this version the extended options are copied from the scheme
// message.
constexpr std::int32_t EXTENDED_VERSION = 483;
// From this version the end screen takes BACK_TO_LOBBY.
constexpr std::int32_t BACK_TO_LOBBY_VERSION = 67;

constexpr std::int32_t SHORT_EXTENDED_TAG = 1026;
constexpr std::uint32_t SHORT_EXTENDED_TAGS = 24;

// The scheme message's lengths.
constexpr std::size_t OLD_SCHEME_LENGTH = 228;
constexpr std::size_t WHOLE_SCHEME_LENGTH = 304;
constexpr std::size_t SHORT_EXTENDED_LENGTH = 404;
constexpr std::size_t LONGEST_SCHEME_LENGTH = 411;
constexpr std::size_t SCHEME_HEADER = 9;
constexpr std::size_t OLD_SCHEME_BYTES = 216;
constexpr std::size_t OLD_SCHEME_ZEROS = 76;
constexpr std::size_t SHORT_EXTENDED_BYTES = 101;
// Where the join dialog copies the extended options from.
constexpr std::size_t EXTENDED_IN_MESSAGE = 301;

constexpr std::size_t FREE_ROWS = 7;
constexpr std::uint8_t MOST_WORMS = 8;
constexpr std::size_t WORMS_IN_GAME = 48;
constexpr std::size_t OLD_WORMS_IN_GAME = 18;
constexpr std::uint8_t DEFAULT_WORMS = 3;
constexpr std::size_t TEAM_NAME_LETTERS = 16;
// Where the add message names the store place the team came from.
constexpr std::size_t BROUGHT_PLACE = 294;
constexpr std::int32_t LAST_COLOUR = 5;
constexpr std::size_t CHAT_LINES = 100;
// The byte after a named map's name (message +35).
constexpr std::size_t NAMED_MAP_FLAG = 33;
// The theme word an old logic version's map file moves (message +44), and
// the value logic -4 moves by one step only.
constexpr std::size_t OLD_THEME_WORD = 36;
constexpr std::uint32_t OLD_THEME_KEPT = 26;

std::int8_t signed_byte(std::uint8_t value) { return static_cast<std::int8_t>(value); }

std::uint32_t word_at(std::span<const std::uint8_t> bytes, std::size_t at) {
    return ByteReader(bytes.subspan(at)).u32();
}

void put_word(std::span<std::uint8_t> bytes, std::size_t at, std::uint32_t value) {
    ByteWriter(bytes.subspan(at)).u32(value);
}

bool row_present(const PlayerRow& player) { return player[row::PRESENT] != 0; }

bool team_active(const TeamData& data) { return data[team::ACTIVE] != 0; }

std::string team_name(const TeamData& data) { return team_text(data, team::NAME); }

// A stored team's name: up to 16 letters (the team store zeroes its 17th).
std::string stored_name(const StoredTeam& team) {
    const auto field = std::span(team).subspan(stored::NAME, TEAM_NAME_LETTERS);
    const auto end = std::ranges::find(field, std::uint8_t{0});
    std::string name;
    std::ranges::transform(field.begin(), end, std::back_inserter(name),
                           [](std::uint8_t letter) { return static_cast<char>(letter); });
    return name;
}

void put_text(PlayerRow& player, std::size_t at, const std::string& text) {
    std::ranges::transform(text, player.begin() + static_cast<std::ptrdiff_t>(at),
                           [](char letter) { return static_cast<std::uint8_t>(letter); });
}

// The lobby, the end screen and the match-over screen each build the chat box
// and send through it.
bool has_chat_box(Step step) { return step == Step::LOBBY || step == Step::END_SCREEN || step == Step::MATCH_OVER; }

}  // namespace

Client::Client(JoinOptions options, const SchemeSource& schemes, Milliseconds now)
    : options_(std::move(options))
    , schemes_(&schemes)
    , started_at_(now) {}

// The join request once the connection is up.
void Client::connected(Milliseconds now) {
    if (step_ != Step::CONNECTING) {
        return;
    }

    RandGenerator random(options_.seed);
    send(join_request(options_.nick, options_.game_id, join_block(random)));
    step_ = Step::JOINING;
    joining_ = Joining::REQUEST_SENT;
    last_answer_ = now;
}

void Client::connect_failed() {
    if (step_ == Step::CONNECTING) {
        finish(End::TIMED_OUT);
    }
}

void Client::received(std::span<const std::uint8_t> bytes, Milliseconds now) {
    if (step_ == Step::ENDED || step_ == Step::CONNECTING) {
        return;
    }

    receiver_.push(bytes);
    drain(now);
}

void Client::drain(Milliseconds now) {
    while (step_ != Step::ENDED) {
        const auto message = receiver_.receive(MAX_MESSAGE_SIZE);

        for (const auto& reply : receiver_.take_replies()) {
            outgoing_.insert(outgoing_.end(), reply.begin(), reply.end());
        }

        if (!message) {
            // A kept lobby message too large for the receive stays kept, so
            // nothing after it can be read; a too large message from the
            // stream was dropped, and the next one may fit. In a joined
            // WORMHEAD lobby, an oversized WORMHEAD_RULES update cannot be
            // ignored without risking stale rules on start.
            if (message.error() == framing::ReceiveError::NO_MESSAGE || receiver_.kept_count() != 0) {
                break;
            }

            if (step_ == Step::LOBBY && !wormhead_rules_.empty() &&
                opcode_of(receiver_.dropped_prefix()) == Opcode::WORMHEAD_RULES) {
                finish(End::INVALID_DATA);
                break;
            }

            continue;
        }

        if (message->empty()) {
            continue;
        }

        if (step_ == Step::JOINING) {
            last_answer_ = now;
            join_message(*message);
        } else if (step_ == Step::END_SCREEN) {
            end_screen_message(*message);
        } else if (step_ == Step::MATCH_OVER) {
            match_over_message(*message);
        } else {
            lobby_message(*message);
        }
    }
}

// The join dialog's countdowns.
void Client::tick(Milliseconds now) {
    if (step_ == Step::CONNECTING && now - started_at_ >= CONNECT_TIMEOUT) {
        finish(End::TIMED_OUT);
    } else if (step_ == Step::JOINING && countdown_ == Countdown::ANSWER && now - last_answer_ >= ANSWER_TIMEOUT) {
        finish(End::TIMED_OUT);
    } else if (step_ == Step::JOINING && countdown_ == Countdown::PASSWORD && now - asked_at_ >= PASSWORD_TIMEOUT) {
        finish(End::PASSWORD_TIMED_OUT);
    }
}

std::optional<Milliseconds> Client::password_deadline() const {
    if (!password_asked() || countdown_ != Countdown::PASSWORD) {
        return std::nullopt;
    }

    return asked_at_ + PASSWORD_TIMEOUT;
}

// The countdown stops before the box is read.
void Client::give_password(std::string_view password) {
    if (!password_asked()) {
        return;
    }

    countdown_ = Countdown::NONE;
    const std::string_view typed = password.substr(0, std::min(password.find('\0'), PASSWORD_SIZE));
    if (typed.empty()) {
        return;
    }

    password_asked_ = false;
    // As WA.exe keeps it.
    options_.password = std::string(typed);
    send_password(typed);
}

void Client::connection_lost() { finish(End::CONNECTION_LOST); }

void Client::leave() {
    if (step_ == Step::END_SCREEN) {
        send(word_message(Opcode::QUITTING, own_row_));
    }

    finish(End::LEFT);
}

bool Client::press_ready() {
    if (!can_press_ready()) {
        return false;
    }

    if (start_pending_) {
        set_own_ready(true);
        start_pending_ = false;
        finish(End::STARTED);
        return true;
    }

    send(ready_flag({.ready = own_ready() ? 0 : 1, .row = own_row_}));
    ready_sent_ = true;
    return true;
}

bool Client::can_press_ready() const {
    if (step_ == Step::END_SCREEN) {
        return start_pending_ || (everyone_back() && !ready_sent_);
    }

    if (step_ != Step::LOBBY || !map_ready_) {
        return false;
    }

    return start_pending_ || (active_teams() >= 1 && !ready_sent_);
}

// The player's own line shows as soon as it goes; the host relays it to the
// others only.
void Client::say(std::string_view line) {
    if (!has_chat_box(step_)) {
        return;
    }

    const std::vector<std::uint8_t> message = lobby::chat(line);
    send(message);
    remember_chat(read_chat(message).value());
}

// The chat box's /away, which the end screen's and the match-over screen's
// boxes take too.
void Client::go_away() {
    if (!has_chat_box(step_)) {
        return;
    }

    away_ = true;
    ready_if_away();
}

bool Client::bring_team(std::uint8_t place, const StoredTeam& team) {
    if (step_ != Step::LOBBY || team_pending_ >= 0) {
        return false;
    }

    const std::string name = stored_name(team);
    const bool full = std::ranges::all_of(teams_, team_active);
    const bool name_used = std::ranges::any_of(
        teams_, [&name](const TeamData& data) { return team_active(data) && team_name(data) == name; });
    const bool too_many_worms = version_ < OLDEST_VERSION && worm_total() >= OLD_WORMS_IN_GAME;
    if (full || name_used || too_many_worms) {
        return false;
    }

    send(lobby::bring_team(own_row_, place, team));
    team_pending_ = place;
    team_pending_name_ = name;
    team_refused_ = false;
    return true;
}

bool Client::take_back_team(std::size_t slot) {
    if (step_ != Step::LOBBY || slot >= teams_.size()) {
        return false;
    }

    // A removed team is zeroed, so its owner is never a guest's row; the
    // active check stays as WA makes it.
    const TeamData& data = teams_.at(slot);
    if (!team_active(data) || signed_byte(data[team::OWNER]) != own_row_) {
        return false;
    }

    send(lobby::take_back_team(team_name(data)));
    return true;
}

framing::Receiver Client::hand_over() { return std::exchange(receiver_, framing::Receiver(framing::Channel::LOBBY)); }

// After the round: the end screen or the match-over screen, every row's back
// flag cleared and the winner reported; the win counted on the lobby's teams.
void Client::round_played(framing::Receiver stream, const RoundOver& over, Milliseconds now) {
    if (step_ != Step::ENDED || end_ != End::STARTED) {
        return;
    }

    receiver_ = std::move(stream);
    receiver_.set_channel(framing::Channel::LOBBY);
    // The lobby's screen is gone once the round has played, and the team it
    // had on its way with it; the end screen takes no echo of it.
    forget_brought_team();

    if (over.end == RoundEnd::UNFINISHED) {
        end_ = End::ROUND_UNFINISHED;
        return;
    }

    if (over.counted) {
        for (TeamData& data : teams_) {
            if (team_active(data) && std::int32_t{data[team::COLOUR]} == over.winner_alliance) {
                ++data[team::WINS];
            }
        }
    }

    for (PlayerRow& player : rows_) {
        player[row::LOADED] = 0;
    }

    end_ = End::NONE;
    start_pending_ = false;
    ready_sent_ = false;

    if (over.end == RoundEnd::NEXT_ROUND) {
        step_ = Step::END_SCREEN;
        // The end screen stays after a later round and clears every ready
        // flag, telling no one; the first round's keeps them.
        if (next_round_) {
            clear_ready();
        }

        send(word_message(Opcode::ROUND_WINNER, over.winner_alliance));
    } else {
        step_ = Step::MATCH_OVER;
        send(word_message(Opcode::MATCH_WINNER, over.winner_alliance));
    }

    drain(now);
}

bool Client::everyone_back() const {
    return std::ranges::all_of(
        rows_, [](const PlayerRow& player) { return !row_present(player) || player[row::LOADED] != 0; });
}

std::vector<std::uint8_t> Client::take_outgoing() { return std::exchange(outgoing_, {}); }

std::size_t Client::player_count() const { return static_cast<std::size_t>(std::ranges::count_if(rows_, row_present)); }

std::vector<LobbyTeam> Client::teams() const {
    std::vector<LobbyTeam> result;

    for (std::size_t slot = 0; slot < teams_.size(); ++slot) {
        if (team_active(teams_[slot])) {
            result.push_back({.slot = slot, .data = teams_[slot]});
        }
    }

    return result;
}

bool Client::own_ready() const { return rows_[static_cast<std::size_t>(own_row_)][row::READY] != 0; }

std::optional<Client::Download> Client::download() const {
    if (download_received_ < 0) {
        return std::nullopt;
    }

    return Download{.total = download_total_, .received = download_received_};
}

void Client::send(std::span<const std::uint8_t> message) {
    const auto framed = framing::frame(framing::Channel::LOBBY, message);
    outgoing_.insert(outgoing_.end(), framed.begin(), framed.end());
}

// The join dialog's answer to opcode 7, and its OK on the password: the
// countdown is gone until the host answers.
void Client::send_password(std::string_view password) {
    version_ = 1;
    countdown_ = Countdown::NONE;
    password_sent_ = true;
    send(password_answer(password));
}

void Client::finish(End end) {
    if (step_ == Step::ENDED) {
        return;
    }

    if (end == End::STARTED) {
        next_round_ = step_ == Step::END_SCREEN;
    }

    step_ = Step::ENDED;
    end_ = end;
}

void Client::join_message(std::span<const std::uint8_t> message) {
    const auto opcode = opcode_of(message);
    if (!opcode) {
        finish(End::INVALID_DATA);
        return;
    }

    if (*opcode == Opcode::PASSWORD_REQUIRED) {
        if (joining_ != Joining::REQUEST_SENT) {
            finish(End::INVALID_DATA);
        } else if (options_.password) {
            send_password(*options_.password);
        } else {
            password_asked_ = true;
            countdown_ = Countdown::PASSWORD;
            // drain() set it as this message came.
            asked_at_ = last_answer_;
        }
    } else if (*opcode == Opcode::ACCEPTED) {
        // The host's answer to the password, if one went.
        password_sent_ = false;
        accept(message);
    } else if (*opcode == Opcode::WRONG_PASSWORD) {
        finish(End::WRONG_PASSWORD);
    } else if (*opcode == Opcode::NICK_REFUSED) {
        finish(End::NICK_REFUSED);
    } else if (*opcode == Opcode::GAME_FULL) {
        finish(End::GAME_FULL);
    } else if (*opcode == Opcode::WRONG_GAME_ID) {
        finish(End::WRONG_GAME_ID);
    } else if (*opcode == Opcode::WRONG_PROTOCOL) {
        finish(End::WRONG_PROTOCOL);
    } else if (*opcode == Opcode::CHALLENGE) {
        const bool answerable = joining_ == Joining::REQUEST_SENT && message.size() >= CHALLENGE_SIZE;
        finish(answerable ? End::UNSUPPORTED_HOST : End::INVALID_DATA);
    } else if (*opcode == Opcode::PLAYER_LIST) {
        take_join_list(message);
    } else if (*opcode == Opcode::TEAM) {
        take_team(message);
    } else if (*opcode == Opcode::SCHEME) {
        take_join_scheme(message);
    } else if (*opcode == Opcode::BUILTIN_SCHEME) {
        take_builtin(message);
    } else if (*opcode == Opcode::WORMHEAD_GREETING) {
        take_wormhead_greeting(message);
    }
}

// WORMHEAD's own: a game with WORMHEAD rules greets the join request with
// them; the answer lets the join go on. A player who cannot play them leaves
// without one.
void Client::take_wormhead_greeting(std::span<const std::uint8_t> message) {
    const auto rules = read_wormhead_greeting(message);
    if (joining_ != Joining::REQUEST_SENT || !rules || !wormhead_rules_.empty() || password_asked_ || password_sent_) {
        finish(End::INVALID_DATA);
        return;
    }

    if (!options_.plays_wormhead_rules || !options_.plays_wormhead_rules(*rules)) {
        finish(End::UNPLAYABLE_RULES);
        return;
    }

    wormhead_rules_ = *rules;
    send(bare(Opcode::WORMHEAD_ANSWER));
}

// The join dialog, opcode 8
void Client::accept(std::span<const std::uint8_t> message) {
    if (joining_ != Joining::REQUEST_SENT) {
        finish(End::INVALID_DATA);
        return;
    }

    version_ = 1;
    const auto version = read_accepted(message);
    if (!version) {
        finish(End::INVALID_DATA);
        return;
    }

    if (*version) {
        version_ = **version;
    }

    send(player_info({.nick = options_.nick,
                      .blob = encode_version_info(options_.version),
                      .flag = options_.flag,
                      .league = {},
                      .league_byte = 0}));
    joining_ = Joining::INFO_SENT;
}

// The join dialog, opcode 11
void Client::take_join_list(std::span<const std::uint8_t> message) {
    const auto list = read_player_list(message, version_);
    if (joining_ != Joining::INFO_SENT || !list) {
        finish(End::INVALID_DATA);
        return;
    }

    set_player_list(*list);
    const VersionRecord host = host_record();
    if (host.version != std::numeric_limits<std::int32_t>::min() && version_ < OLDEST_VERSION) {
        version_ = host.version;
    }

    // WA.exe's unsigned compare of tag0 - 1026, wrapping as the 32-bit
    // difference does.
    short_extended_ =
        static_cast<std::uint32_t>(host.tag0) - static_cast<std::uint32_t>(SHORT_EXTENDED_TAG) < SHORT_EXTENDED_TAGS;
    joining_ = Joining::LIST_TAKEN;
}

void Client::set_player_list(const PlayerList& list) {
    own_row_ = list.own_row;
    rows_ = list.rows;
}

// The join dialog, opcode 12
void Client::take_team(std::span<const std::uint8_t> message) {
    const auto team = read_team(message);
    if (joining_ != Joining::LIST_TAKEN || !team) {
        finish(End::INVALID_DATA);
        return;
    }

    const auto slot = static_cast<std::size_t>(team->slot);
    const std::int32_t owner = signed_byte(team->team[team::OWNER]);
    if (team_active(teams_[slot]) || !owner_allowed(owner) || owner == own_row_) {
        finish(End::INVALID_DATA);
        return;
    }

    teams_[slot] = team->team;
}

// The join dialog, opcode 13
void Client::take_join_scheme(std::span<const std::uint8_t> message) {
    const auto scheme = read_scheme(message);
    if (joining_ != Joining::LIST_TAKEN || !scheme) {
        scheme_valid_ = false;
        finish(End::INVALID_DATA);
        return;
    }

    scheme_valid_ = true;
    load_builtin(scheme->builtin);

    if (scheme->length < WHOLE_SCHEME_LENGTH) {
        copy_scheme(scheme->bytes, OLD_SCHEME_BYTES);
    } else {
        copy_scheme(scheme->bytes, SCHEME_EXTENDED_OFFSET);
        default_extended();
        const auto extended = std::span(scheme->bytes).subspan(SCHEME_EXTENDED_OFFSET);

        if (scheme->length > WHOLE_SCHEME_LENGTH && version_ >= EXTENDED_VERSION) {
            if (!short_extended_) {
                const std::size_t count = std::min(scheme->length, LONGEST_SCHEME_LENGTH) - EXTENDED_IN_MESSAGE;
                std::ranges::copy(extended.first(count), scheme_.begin() + SCHEME_EXTENDED_OFFSET);
            } else if (scheme->length >= SHORT_EXTENDED_LENGTH) {
                std::ranges::copy(extended.first(SHORT_EXTENDED_BYTES), scheme_.begin() + SCHEME_EXTENDED_OFFSET);
            }
        }
    }

    scheme_valid_ = schemes_->extended_valid(scheme_);
    scheme_modified_ = scheme->modified != 0;
    step_ = Step::LOBBY;
    admitted_ = true;
}

// The join dialog and the lobby, opcode 31
void Client::take_builtin(std::span<const std::uint8_t> message) {
    const auto index = read_builtin_scheme(message);
    if (step_ == Step::JOINING && (joining_ != Joining::LIST_TAKEN || !index)) {
        scheme_valid_ = false;
        finish(End::INVALID_DATA);
        return;
    }

    if (!index) {
        scheme_valid_ = false;
        return;
    }

    scheme_valid_ = true;
    load_builtin(*index);
    step_ = Step::LOBBY;
    admitted_ = true;
}

// The built-in scheme, or the custom scheme's name.
void Client::load_builtin(std::int32_t index) {
    scheme_builtin_ = -1;

    if (index < 0) {
        return;
    }

    const auto body = schemes_->builtin(index);
    if (body) {
        scheme_ = *body;
        scheme_builtin_ = index;
    }
}

// The scheme's first `count` bytes from the message, the rest of the first 292
// zero when fewer came (the join dialog's and the lobby's 216-byte schemes).
void Client::copy_scheme(std::span<const std::uint8_t> bytes, std::size_t count) {
    std::ranges::copy(bytes.first(count), scheme_.begin());

    if (count == OLD_SCHEME_BYTES) {
        std::ranges::fill_n(scheme_.begin() + OLD_SCHEME_BYTES, OLD_SCHEME_ZEROS, std::uint8_t{0});
    }
}

void Client::default_extended() {
    std::ranges::copy(schemes_->default_extended(), scheme_.begin() + SCHEME_EXTENDED_OFFSET);
}

// The lobby's messages; what the lobby does not take goes to the lobby's
// second handler.
void Client::lobby_message(std::span<const std::uint8_t> message) {
    const auto opcode = opcode_of(message);
    if (!opcode) {
        return;
    }

    if (*opcode == Opcode::PLAYER_LIST) {
        take_lobby_list(message);
    } else if (*opcode == Opcode::SCHEME) {
        take_lobby_scheme(message);
    } else if (*opcode == Opcode::BUILTIN_SCHEME) {
        take_builtin(message);
    } else if (*opcode == Opcode::PLAYER_JOINED) {
        take_player_joined(message);
    } else if (*opcode == Opcode::TEAM_REMOVED) {
        take_team_removed(message);
    } else if (const auto offset = option_offset(*opcode)) {
        take_option(message, *offset);
    } else if (*opcode == Opcode::TEAM_COLOUR || *opcode == Opcode::TEAM_COLOUR_GROUP) {
        take_colour(message, *opcode == Opcode::TEAM_COLOUR_GROUP);
    } else if (*opcode == Opcode::TEAM_HANDICAP) {
        take_handicap(message);
    } else if (*opcode == Opcode::TEAM_WORMS) {
        take_worms(message);
    } else if (*opcode == Opcode::PLAYER_LEFT) {
        take_player_left(message);
    } else if (*opcode == Opcode::TEAM_ADDED) {
        take_team_added(message);
    } else if (*opcode == Opcode::TEAM_REFUSED) {
        // Opcode 42: the team brought is given up.
        if (team_pending_ >= 0) {
            team_pending_ = -1;
            team_refused_ = true;
        }
    } else if (*opcode == Opcode::WORMHEAD_RULES) {
        take_wormhead_rules(message);
    } else {
        base_message(message, *opcode);
    }
}

// WORMHEAD's own: a mid-lobby update to a WORMHEAD game's rules. A WA
// compatibility lobby leaves it alone so it never becomes a WORMHEAD game.
void Client::take_wormhead_rules(std::span<const std::uint8_t> message) {
    if (wormhead_rules_.empty()) {
        return;
    }

    const auto rules = read_wormhead_rules(message);
    if (!rules) {
        finish(End::INVALID_DATA);
        return;
    }

    if (!options_.plays_wormhead_rules(*rules)) {
        finish(End::UNPLAYABLE_RULES);
        return;
    }

    wormhead_rules_ = *rules;
    ready_sent_ = false;
    clear_ready();
    send(bare(Opcode::WORMHEAD_RULES_ANSWER));
}

// The end screen's own messages, then the base's.
void Client::end_screen_message(std::span<const std::uint8_t> message) {
    const auto opcode = opcode_of(message);
    if (!opcode) {
        return;
    }

    if (*opcode == Opcode::PLAYER_LEFT) {
        if (const auto left = read_player_left(message)) {
            clear_row(static_cast<std::size_t>(*left));
            send_not_ready();
        }
    } else if (*opcode == Opcode::BACK_TO_LOBBY) {
        if (version_ >= BACK_TO_LOBBY_VERSION) {
            back_to_lobby();
        }
    } else if (*opcode == Opcode::RETURN_CALL) {
        take_return_call();
    } else if (*opcode == Opcode::RETURNED_ROWS) {
        take_returned_rows(message);
    } else if (*opcode == Opcode::QUIT_TAKEN) {
        finish(End::QUIT_TAKEN);
    } else {
        base_message(message, *opcode);
    }
}

// The match-over screen takes these alone.
void Client::match_over_message(std::span<const std::uint8_t> message) {
    const auto opcode = opcode_of(message);
    if (!opcode) {
        return;
    }

    if (*opcode == Opcode::CHAT) {
        take_chat(message);
    } else if (*opcode == Opcode::PLAYER_LEFT) {
        if (const auto left = read_player_left(message)) {
            clear_row(static_cast<std::size_t>(*left));
        }
    } else if (*opcode == Opcode::BACK_TO_LOBBY) {
        back_to_lobby();
    } else if (*opcode == Opcode::RETURN_CALL) {
        take_return_call();
    } else if (*opcode == Opcode::RETURNED_ROWS) {
        take_returned_rows(message);
    }
}

// The end screen and the match-over screen, opcode 36: the host is back; the
// client answers until its own row is marked back.
void Client::take_return_call() {
    rows_[0][row::LOADED] = 1;

    if (rows_[static_cast<std::size_t>(own_row_)][row::LOADED] == 0) {
        send(word_message(Opcode::RETURNED, own_row_));
    }
}

// The end screen and the match-over screen, opcode 38
void Client::take_returned_rows(std::span<const std::uint8_t> message) {
    const auto flags = read_returned_rows(message);
    if (!flags) {
        return;
    }

    for (std::size_t at = 0; at < PLAYER_ROWS; ++at) {
        rows_[at][row::LOADED] = (*flags)[at];
    }
}

// Opcode 30: the host's lobby again: every team's wins cleared, no start
// pending, the ready button as new. WA.exe waits for its window to be active
// first; the client goes back at once.
void Client::back_to_lobby() {
    for (TeamData& data : teams_) {
        data[team::WINS] = 0;
    }

    step_ = Step::LOBBY;
    start_pending_ = false;
    ready_sent_ = false;
    // Opening the lobby again clears every ready flag, this player's own too,
    // and tells the host nothing.
    clear_ready();
    forget_brought_team();
    // Away stays through the round, which puts the notice back and readies
    // nobody.
}

// The lobby's screen made again, with no team on its way.
void Client::forget_brought_team() {
    team_pending_ = -1;
    team_pending_name_.clear();
    team_refused_ = false;
}

void Client::base_message(std::span<const std::uint8_t> message, Opcode opcode) {
    if (opcode == Opcode::CHAT) {
        take_chat(message);
    } else if (opcode == Opcode::READY) {
        take_ready(message);
    } else if (opcode == Opcode::GAME_CLOSED) {
        finish(End::GAME_CLOSED);
    } else if (opcode == Opcode::START) {
        take_start(message);
    } else if (opcode == Opcode::MAP) {
        take_named_map(message);
    } else if (opcode == Opcode::MAP_FILE) {
        take_map_file(message);
    } else if (opcode == Opcode::MAP_CHUNK) {
        take_map_chunk(message);
    }
}

// The lobby, opcode 11: only while no player is known (WA.exe also asks for no
// team, which follows: every team's owner is a present row).
void Client::take_lobby_list(std::span<const std::uint8_t> message) {
    if (player_count() != 0) {
        return;
    }

    const auto list = read_player_list(message, version_);
    if (list) {
        set_player_list(*list);
    }
}

// The lobby, opcode 13
void Client::take_lobby_scheme(std::span<const std::uint8_t> message) {
    const auto scheme = read_scheme(message);
    if (!scheme) {
        scheme_valid_ = false;
        return;
    }

    scheme_valid_ = true;
    load_builtin(scheme->builtin);

    if (scheme->length < WHOLE_SCHEME_LENGTH) {
        if (version_ >= EXTENDED_VERSION && scheme->length != OLD_SCHEME_LENGTH) {
            scheme_valid_ = false;
            return;
        }

        copy_scheme(scheme->bytes, OLD_SCHEME_BYTES);
    } else {
        default_extended();

        if (version_ < EXTENDED_VERSION || scheme->length == WHOLE_SCHEME_LENGTH) {
            copy_scheme(scheme->bytes, SCHEME_EXTENDED_OFFSET);
        } else if (short_extended_) {
            if (scheme->length != SHORT_EXTENDED_LENGTH) {
                scheme_valid_ = false;
                return;
            }

            copy_scheme(scheme->bytes, SCHEME_EXTENDED_OFFSET + SHORT_EXTENDED_BYTES);
        } else {
            copy_scheme(scheme->bytes, std::min(scheme->length, LONGEST_SCHEME_LENGTH) - SCHEME_HEADER);
        }
    }

    scheme_valid_ = schemes_->extended_valid(scheme_);

    if (scheme_valid_) {
        scheme_modified_ = scheme->modified != 0;
    }
}

// The lobby, opcode 14: a player joins the player table.
void Client::take_player_joined(std::span<const std::uint8_t> message) {
    // Whatever the add does, every ready flag goes, as the host's do.
    clear_ready();

    const auto player = read_player_joined(message);
    if (!player) {
        return;
    }

    const auto same_nick = [&player](const PlayerRow& other) {
        return row_present(other) && row_text(other, row::NICK) == player->nick;
    };
    const bool flag_fine = player->flag >= 1 && player->flag <= 50;
    const bool nick_fine = version_ < NICK_CHECK_VERSION || nick_allowed(player->nick);
    if (!flag_fine || !nick_fine || std::ranges::any_of(rows_, same_nick)) {
        return;
    }

    const auto free_row = std::ranges::find_if_not(rows_.begin(), rows_.begin() + FREE_ROWS, row_present);
    if (free_row == rows_.begin() + FREE_ROWS) {
        return;
    }

    const auto at = static_cast<std::size_t>(free_row - rows_.begin());
    clear_row(at);
    PlayerRow& added = rows_[at];
    put_text(added, row::NICK, player->nick);
    std::ranges::copy(std::span(player->blob).first(VERSION_BLOB_SIZE - 1), added.begin() + row::BLOB);
    put_text(added, row::LEAGUE, player->league);
    ByteWriter(std::span(added).subspan(row::MACHINE)).u16(static_cast<std::uint16_t>(player->machine));
    ByteWriter(std::span(added).subspan(row::FLAG)).u32(static_cast<std::uint32_t>(player->flag));
    added[row::PRESENT] = 1;
    added[row::LOADED] = 1;
    added[row::LEAGUE_BYTE] = player->league_byte;
}

// The lobby, opcode 16: a team removed by name.
void Client::take_team_removed(std::span<const std::uint8_t> message) {
    const auto name = read_team_removed(message);
    if (!name) {
        return;
    }

    for (TeamData& data : teams_) {
        if (team_active(data) && team_name(data) == *name) {
            data = {};
            return;
        }
    }
}

// The lobby, opcodes 17-21 and 29
void Client::take_option(std::span<const std::uint8_t> message, std::size_t offset) {
    const auto value = read_option(message);
    if (!value) {
        return;
    }

    scheme_[offset] = *value;
    scheme_modified_ = true;
}

// The lobby, opcodes 22 and 50: a team's colour, or its group's.
void Client::take_colour(std::span<const std::uint8_t> message, bool group) {
    const auto step = read_team_step(message);
    if (!step) {
        return;
    }

    TeamData& changed = teams_[step->slot];
    std::int64_t colour = std::int64_t{changed[team::COLOUR]} + step->step;
    if (colour < 0) {
        colour = LAST_COLOUR;
    } else if (colour > LAST_COLOUR) {
        colour = 0;
    }

    const auto owner = changed[team::OWNER];

    for (TeamData& data : teams_) {
        if (&data == &changed || (group && team_active(data) && data[team::OWNER] == owner)) {
            data[team::COLOUR] = static_cast<std::uint8_t>(colour);
        }
    }
}

// The lobby, opcode 23
void Client::take_handicap(std::span<const std::uint8_t> message) {
    const auto step = read_team_step(message);
    if (!step) {
        return;
    }

    TeamData& data = teams_[step->slot];
    std::int64_t handicap = std::int64_t{step->step} + signed_byte(data[team::HANDICAP]);
    if (handicap < -1) {
        handicap = 1;
    } else if (handicap > 1) {
        handicap = -1;
    }

    data[team::HANDICAP] = static_cast<std::uint8_t>(handicap);
}

// The lobby, opcode 24: a team's worms.
void Client::take_worms(std::span<const std::uint8_t> message) {
    const auto step = read_team_step(message);
    if (!step) {
        return;
    }

    TeamData& data = teams_[step->slot];
    const std::int64_t worms = std::int64_t{data[team::WORMS]} + step->step;
    const std::int64_t total = static_cast<std::int64_t>(worm_total()) + step->step;
    const std::size_t most = version_ < OLDEST_VERSION ? OLD_WORMS_IN_GAME : WORMS_IN_GAME;
    if (worms < 1 || worms > MOST_WORMS || total > static_cast<std::int64_t>(most)) {
        return;
    }

    data[team::WORMS] = static_cast<std::uint8_t>(worms);
}

// The lobby, opcode 25
void Client::take_player_left(std::span<const std::uint8_t> message) {
    const auto row = read_player_left(message);
    if (!row) {
        return;
    }

    clear_row(static_cast<std::size_t>(*row));

    if (host_record().version < READY_KEPT_ON_LEAVE_VERSION) {
        send_not_ready();
    }
}

// The lobby, opcode 26
void Client::take_team_added(std::span<const std::uint8_t> message) {
    const auto added = read_team_added(message);
    if (!added || !owner_allowed(added->owner)) {
        return;
    }

    // The player's own team is the echo of the one brought (its store place
    // 0..255 as it was sent); another player's of the same name gives that
    // one up once it is in.
    const bool own = added->owner == own_row_;
    if (own && (team_pending_ < 0 || added->bytes[BROUGHT_PLACE] != team_pending_)) {
        return;
    }

    const bool clash = !own && team_pending_ >= 0 && added->name == team_pending_name_;

    const auto free_slot = std::ranges::find_if_not(teams_, team_active);
    const auto same_name = [&added](const TeamData& data) {
        return team_active(data) && team_name(data) == added->name;
    };

    if (free_slot == teams_.end() || std::ranges::any_of(teams_, same_name)) {
        return;
    }

    // The colour of the owner's first team, else the first free one.
    const auto owner = static_cast<std::uint8_t>(added->owner);
    const auto same_owner = std::ranges::find_if(
        teams_, [owner](const TeamData& data) { return team_active(data) && data[team::OWNER] == owner; });
    std::int8_t colour = 0;
    if (same_owner != teams_.end()) {
        colour = signed_byte((*same_owner)[team::COLOUR]);
    } else {
        // A free slot leaves at least one of the six colours free.
        std::array<bool, LAST_COLOUR + 1> used{};

        for (const TeamData& data : teams_) {
            if (team_active(data)) {
                used.at(data[team::COLOUR]) = true;
            }
        }

        colour = static_cast<std::int8_t>(std::ranges::find(used, false) - used.begin());
    }

    *free_slot = team_from_added(added->bytes, colour, DEFAULT_WORMS);

    if (own || clash) {
        team_pending_ = -1;
        team_refused_ = clash;
    }
}

// The lobby, opcode 15
void Client::take_ready(std::span<const std::uint8_t> message) {
    const auto flag = read_ready_flag(message);
    if (!flag || flag->row < 0 || static_cast<std::size_t>(flag->row) >= PLAYER_ROWS) {
        return;
    }

    rows_[static_cast<std::size_t>(flag->row)][row::READY] = static_cast<std::uint8_t>(flag->ready);

    if (flag->row == own_row_) {
        ready_sent_ = false;
    }

    // The host turned ready: away, with the map in, the player is too. Any
    // value but 0 counts, whatever byte the row keeps of it.
    if (away_ && flag->row == 0 && flag->ready != 0 && map_ready_) {
        send_ready();
    }
}

// The lobby, opcode 28
void Client::take_start(std::span<const std::uint8_t> message) {
    auto start = read_start(message, version_);
    if (!start) {
        finish(End::START_REFUSED);
        return;
    }

    if (start->logic_version) {
        version_ = std::max(version_, *start->logic_version);
    } else {
        start->logic_version = version_;
    }

    start_ = *start;

    if (!scheme_valid_ || download_received_ >= 0) {
        finish(End::START_REFUSED);
    } else if (own_ready()) {
        finish(End::STARTED);
    } else {
        start_pending_ = true;
    }
}

// The lobby, opcode 32 (a map it refuses is dropped): the name and the byte at
// +35.
void Client::take_named_map(std::span<const std::uint8_t> message) {
    const auto map = read_map(message);
    map_ready_ = map.has_value();

    if (!map) {
        return;
    }

    // A new map takes back every ready flag, the host's included, as the host
    // clears its own.
    clear_ready();
    map_.name = map->text;
    map_.flag = map->bytes[NAMED_MAP_FLAG] != 0;
}

// The lobby, opcode 33: the file (WA.exe writes data\current.thm) and no name.
// Under logic version -1 WA.exe first moves a type 1 or 2 theme's dword at +36
// down a step of 0x10000 (at -4 two steps when it is 26).
void Client::take_map_file(std::span<const std::uint8_t> message) {
    auto file = read_map_file(message);
    map_ready_ = file.has_value();

    if (!file) {
        return;
    }

    if (version_ < -1 && file->size() >= OLD_THEME_WORD + 4) {
        const std::uint32_t type = word_at(*file, 0);
        if (type == 1 || type == 2) {
            const std::uint32_t word = word_at(*file, OLD_THEME_WORD);
            const std::uint32_t steps = version_ == -4 && word == OLD_THEME_KEPT ? 2 : 1;
            put_word(*file, OLD_THEME_WORD, word - (steps << 16));
        }
    }

    clear_ready();
    map_.name.clear();
    map_.file = std::move(*file);
    map_.oversized = false;
}

// The lobby, opcode 43: a piece of the map file.
void Client::take_map_chunk(std::span<const std::uint8_t> message) {
    const auto chunk = read_map_chunk(message);
    if (!chunk) {
        map_ready_ = false;
        return;
    }

    const auto length = static_cast<std::int32_t>(chunk->data.size());

    // Only a host older than 121 is told the ready flag went; the flags go
    // here either way.
    if (chunk->offset == 0 && host_record().version < READY_KEPT_ON_MAP_VERSION) {
        send_not_ready();
    }

    // The first piece makes data\temp.thm anew; each is written at its
    // offset.
    if (chunk->offset == 0) {
        clear_ready();
        download_.clear();
        download_oversized_ = false;
    }

    // A file past max_map_file is only noted, however its pieces go on.
    const auto end = static_cast<std::size_t>(chunk->offset) + chunk->data.size();
    if (end > MAX_MAP_FILE) {
        download_oversized_ = true;
        download_.clear();
    }

    if (!download_oversized_) {
        if (download_.size() < end) {
            download_.resize(end);
        }

        std::ranges::copy(chunk->data, download_.begin() + static_cast<std::ptrdiff_t>(chunk->offset));
    }

    download_total_ = chunk->total;
    download_received_ = chunk->offset + length;
    set_own_ready(false);

    if (download_received_ >= download_total_) {
        // temp.thm becomes current.thm, and the name goes.
        download_received_ = -1;
        map_ready_ = true;
        map_.name.clear();
        map_.file = std::move(download_);
        map_.oversized = download_oversized_;
        download_.clear();
        download_oversized_ = false;
        // WORMHEAD's own: the host drops a ready that reaches it while it still
        // sends the pieces, and never answers it. Now that they are all here
        // the button takes a press again.
        if (!wormhead_rules_.empty()) {
            ready_sent_ = false;
        }

        // The map loaded.
        ready_if_away();
    }
}

// The lobby, opcode 0
void Client::take_chat(std::span<const std::uint8_t> message) {
    auto line = read_chat(message);
    if (!line) {
        return;
    }

    remember_chat(std::move(*line));
}

void Client::remember_chat(ChatLine&& line) {
    chat_.push_back(std::move(line));

    if (chat_.size() > CHAT_LINES) {
        chat_.pop_front();
    }
}

void Client::set_own_ready(bool ready) { rows_[static_cast<std::size_t>(own_row_)][row::READY] = ready ? 1 : 0; }

void Client::clear_ready() {
    for (PlayerRow& player : rows_) {
        player[row::READY] = 0;
    }
}

// The ready flag taken back, and the host told.
void Client::send_not_ready() {
    if (!own_ready()) {
        return;
    }

    set_own_ready(false);
    send(ready_flag({.ready = 0, .row = own_row_}));
}

// The ready flag set, and the host told, only when it was off.
void Client::send_ready() {
    if (own_ready()) {
        return;
    }

    set_own_ready(true);
    send(ready_flag({.ready = 1, .row = own_row_}));
}

void Client::ready_if_away() {
    if (!away_ || rows_[0][row::READY] == 0 || !map_ready_) {
        return;
    }

    send_ready();
}

// A row's leaving: the row and its player's teams.
void Client::clear_row(std::size_t at) {
    rows_[at] = {};

    for (TeamData& data : teams_) {
        if (team_active(data) && signed_byte(data[team::OWNER]) == static_cast<std::int32_t>(at)) {
            data = {};
        }
    }
}

// The host's version record, row 0's.
VersionRecord Client::host_record() const {
    if (!row_present(rows_[0])) {
        return {};
    }

    return decode_version_info(std::span(rows_[0]).subspan(row::BLOB, VERSION_BLOB_SIZE));
}

std::size_t Client::worm_total() const {
    std::size_t total = 0;

    for (const TeamData& data : teams_) {
        if (team_active(data)) {
            total += data[team::WORMS];
        }
    }

    return total;
}

// A team's owner: a row, or from version 476 down to -100 for the host's;
// the row it names (the host's for a negative owner) must be present.
bool Client::owner_allowed(std::int32_t owner) const {
    const std::int32_t lowest = version_ < HOST_TEAM_VERSION ? 0 : LOWEST_HOST_TEAM_OWNER;
    if (owner < lowest || owner >= static_cast<std::int32_t>(PLAYER_ROWS)) {
        return false;
    }

    return row_present(rows_[static_cast<std::size_t>(std::max(owner, 0))]);
}

std::size_t Client::active_teams() const {
    return static_cast<std::size_t>(std::ranges::count_if(teams_, team_active));
}

}  // namespace wh::protocol::lobby

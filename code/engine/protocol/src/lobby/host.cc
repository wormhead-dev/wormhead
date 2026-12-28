// SPDX-License-Identifier: GPL-3.0-or-later
// The host's lobby: the join handler, the lobby's message handlers, the 10 ms
// pass, what the host sends a player who joins (the player list, the teams,
// the scheme, the map and its pieces), the host screen's own changes and the
// start, and the screens after a round (the end screen and the match-over
// screen).
#include <wh/protocol/lobby/host.hh>

#include <wh/ids/version_mode.hh>
#include <wh/protocol/bytes.hh>

#include <algorithm>
#include <cstdint>
#include <iterator>
#include <utility>

namespace wh::protocol::lobby {

namespace {

constexpr std::size_t OPCODE_SIZE = 2;
constexpr std::size_t HEADER_SIZE = 4;
constexpr std::size_t CHAT_SIZE = 3;
constexpr std::size_t READY_SIZE = 12;
constexpr std::size_t TEAM_REMOVED_SIZE = 22;
constexpr std::size_t MAX_CHAT_LINES = 100;
// Ours (WA.exe keeps none): as many as the chat lines.
constexpr std::size_t MAX_REFUSED_PLAYERS = 100;

// The join request's first version word.
constexpr std::uint32_t FIRST_VERSION_BASE = 16000000;
constexpr std::int32_t UNVERSIONED = -3;
constexpr std::int32_t OLD_BUILD_VERSION = -4;
// From here a join always names the host's game id.
constexpr std::int32_t GAME_ID_VERSION = 160;
// The ACCEPTED message's version (WA.exe writes 500).
constexpr std::int32_t ACCEPTED_VERSION = 500;

// The scheme's lengths: logic versions under 483 take 304 bytes, a row whose
// blob says its extended options stop early 404, others up to the last
// extended option that is not its default.
constexpr std::int32_t FULL_SCHEME_VERSION = 483;
constexpr std::size_t OLD_SCHEME_LENGTH = 304;
constexpr std::size_t SHORT_EXTENDED_LENGTH = 404;
constexpr std::size_t SCHEME_LENGTH_BASE = 302;
constexpr std::size_t FIRST_COMPARED_EXTENDED = 3;
constexpr std::int32_t SHORT_EXTENDED_LOW = 1026;
constexpr std::uint32_t SHORT_EXTENDED_COUNT = 24;
// A map file's kind the logic version of its own does not say, and the version
// that takes it.
constexpr std::int32_t KIND_MINUS_FOUR = -4;
constexpr std::int32_t KIND_MINUS_FOUR_VERSION = 322;
// Below this a player takes back its ready flag on a team's worm count
// (opcode 24), which the host sends as a map file's pieces start.
constexpr std::int32_t PIECE_UNREADY_VERSION = 121;

constexpr std::int32_t LOWEST_FLAG = 1;
constexpr std::int32_t HIGHEST_FLAG = 50;
constexpr std::size_t LAST_COLOUR = 5;
// The host's row's machine.
constexpr std::int16_t HOST_MACHINE = -1;
// The worms of a joining player's team when the host's setting gives none.
constexpr std::int32_t DEFAULT_TEAM_WORMS = 3;

// A team's handicap (-1 to 1), worms (1 to 8) and the lobby's worms at most.
constexpr std::int32_t LOWEST_HANDICAP = -1;
constexpr std::int32_t HIGHEST_HANDICAP = 1;
constexpr std::int32_t FEWEST_WORMS = 1;
constexpr std::int32_t MOST_WORMS = 8;
constexpr std::int32_t MOST_LOBBY_WORMS = 48;

// The host's own logic version, the newest the start takes.
constexpr std::int32_t HOST_VERSION = 500;
// 3.6.28.22: with an older player WA.exe refuses the start; 80-83 play as
// 79 when the scheme has the laser sight.
constexpr std::int32_t CONFLICT_VERSION = 80;
constexpr std::int32_t LAST_LASER_VERSION = 83;
constexpr std::int32_t LASER_FALLBACK_VERSION = 79;
// The players' oldest at 301-307 plays as 7 versions older.
constexpr std::int32_t FIRST_SHIFTED_VERSION = 301;
constexpr std::int32_t LAST_SHIFTED_VERSION = 307;
constexpr std::int32_t SHIFTED_VERSIONS = 7;
// Below this a player is sent the scheme again at the start when it holds a
// value those builds lack.
constexpr std::int32_t OLD_SCHEME_VERSION = 121;
// From here a player takes BACK_TO_LOBBY in the end screen.
constexpr std::int32_t BACK_TO_LOBBY_VERSION = 67;
// Below this a player is sent a generated map's name again when the lobby
// comes back.
constexpr std::int32_t MAP_AGAIN_VERSION = 134;

// The scheme body's bytes the start and the start button read (the body is
// the .wsc file from its sixth byte).
namespace scheme_byte {
constexpr std::size_t FALL_DAMAGE = 0x05;
constexpr std::size_t ARTILLERY_MODE = 0x06;
constexpr std::size_t STOCKPILING = 0x08;
constexpr std::size_t SUDDEN_DEATH = 0x0A;
constexpr std::size_t WATER_RISE = 0x0B;
constexpr std::size_t DONOR_CARDS = 0x0D;
constexpr std::size_t UTILITY_CRATES = 0x10;
constexpr std::size_t HAZARD_OBJECTS = 0x11;
constexpr std::size_t MINE_DELAY = 0x12;
constexpr std::size_t DUD_MINES = 0x13;
constexpr std::size_t NUMBER_OF_WINS = 0x18;
constexpr std::size_t LASER_SIGHT_AMMO = 0xC8;
}  // namespace scheme_byte

std::int8_t signed_byte(std::uint8_t value) { return static_cast<std::int8_t>(value); }

bool team_active(const TeamData& data) { return data[team::ACTIVE] != 0; }

std::string team_name(const TeamData& data) { return team_text(data, team::NAME); }

bool row_present(const PlayerRow& player) { return player[row::PRESENT] != 0; }

void put_text(std::span<std::uint8_t> out, std::string_view text) {
    std::ranges::transform(text, out.begin(), [](char letter) { return static_cast<std::uint8_t>(letter); });
}

void put_machine(PlayerRow& player, std::int16_t machine) {
    ByteWriter(std::span(player).subspan(row::MACHINE)).u16(static_cast<std::uint16_t>(machine));
}

std::int16_t machine_of(const PlayerRow& player) { return ByteReader(std::span(player).subspan(row::MACHINE)).s16(); }

void put_flag(PlayerRow& player, std::int32_t flag) {
    ByteWriter(std::span(player).subspan(row::FLAG)).u32(static_cast<std::uint32_t>(flag));
}

// A player of `version` can play a map or a scheme whose oldest version is
// `oldest`: -4 is taken from 322, -2 by every player the host takes.
bool takes(std::int32_t version, std::int32_t oldest) {
    return oldest == KIND_MINUS_FOUR ? version >= KIND_MINUS_FOUR_VERSION : version >= oldest;
}

// The laser sight is in the scheme: its ammunition, or utility crates.
bool laser_sight(const SchemeBody& body) {
    return body[scheme_byte::LASER_SIGHT_AMMO] != 0 || static_cast<std::int8_t>(body[scheme_byte::UTILITY_CRATES]) > 0;
}

// The start's unsigned checks: a value builds older than 121 lack.
bool old_builds_lack(const SchemeBody& body) {
    const std::uint8_t hazards = body[scheme_byte::HAZARD_OBJECTS];
    return body[scheme_byte::ARTILLERY_MODE] > 1 ||
           (body[scheme_byte::STOCKPILING] > 2 && body[scheme_byte::NUMBER_OF_WINS] != 0) ||
           body[scheme_byte::DONOR_CARDS] > 1 || body[scheme_byte::SUDDEN_DEATH] > 3 ||
           body[scheme_byte::WATER_RISE] > 3 || (hazards >= 3 && hazards <= 4) || (hazards >= 6 && hazards <= 7) ||
           body[scheme_byte::DUD_MINES] > 1 || body[scheme_byte::MINE_DELAY] > 4 || body[scheme_byte::FALL_DAMAGE] > 1;
}

// The start plays the newest plain version (wh/ids/version_mode.hh) at or
// below the players' oldest, which is always 59 or newer.
std::int32_t played_version(std::int32_t oldest) {
    std::int32_t version = oldest;
    while (ids::version_mode(version) != ids::VersionMode::PLAIN) {
        --version;
    }

    return version;
}

// The message with its zero word cleared, as the host echoes it.
std::vector<std::uint8_t> echoed(std::span<const std::uint8_t> message, std::size_t size) {
    std::vector<std::uint8_t> echo(message.begin(), message.begin() + static_cast<std::ptrdiff_t>(size));
    echo[OPCODE_SIZE] = 0;
    echo[OPCODE_SIZE + 1] = 0;
    return echo;
}

}  // namespace

// The host's own row, when the lobby has none yet.
Host::Host(HostOptions options, const SchemeSource& schemes) : options_(std::move(options)), schemes_(&schemes) {
    PlayerRow& own = rows_[0];
    put_text(std::span(own).subspan(row::NICK, NICK_SIZE - 1),
             std::string_view(options_.nick).substr(0, NICK_SIZE - 1));
    const VersionBlob blob = encode_version_info(options_.version);
    std::ranges::copy(blob, own.begin() + row::BLOB);
    put_machine(own, HOST_MACHINE);
    put_flag(own, options_.flag);
    own[row::PRESENT] = 1;
    own[row::LOADED] = 1;
    own[row::LEAGUE_BYTE] = options_.league_byte;
}

std::optional<std::size_t> Host::accept(std::uint32_t address) {
    if (stage_ != HostStage::LOBBY) {
        return std::nullopt;
    }

    for (std::size_t slot = 0; slot < HOST_SLOTS; ++slot) {
        Slot& free = slots_.at(slot);
        if (free.step == SlotStep::FREE) {
            free.step = SlotStep::JOINING;
            free.receiver = framing::Receiver(framing::Channel::LOBBY);
            free.outgoing.clear();
            free.address = address;
            free.nick.clear();
            free.lost = false;
            free.greeted_at = 0;
            free.quitting = false;
            free.rules_changed = false;
            free.pending_rules_acks = 0;
            return slot;
        }
    }

    return std::nullopt;
}

void Host::received(std::size_t slot, std::span<const std::uint8_t> bytes) {
    Slot& from = slots_.at(slot);
    if (stage_ == HostStage::PLAYING || stage_ == HostStage::ENDED || from.step == SlotStep::FREE ||
        from.step == SlotStep::CLOSED || from.lost) {
        return;
    }

    from.receiver.push(bytes);
    drain(slot);
}

void Host::drain(std::size_t slot) {
    Slot& from = slots_.at(slot);
    while (from.step != SlotStep::CLOSED) {
        const auto message = from.receiver.receive(MAX_MESSAGE_SIZE);

        for (const auto& reply : from.receiver.take_replies()) {
            from.outgoing.insert(from.outgoing.end(), reply.begin(), reply.end());
        }

        if (!message) {
            // A kept lobby message too large for the receive stays kept, so
            // nothing after it can be read; a too large message from the
            // stream was dropped, and the next one may fit.
            if (message.error() == framing::ReceiveError::NO_MESSAGE || from.receiver.kept_count() != 0) {
                break;
            }

            continue;
        }

        if (message->empty()) {
            continue;
        }

        if (from.step != SlotStep::LOBBY) {
            join_message(slot, *message);
        } else if (stage_ == HostStage::END_SCREEN) {
            end_screen_message(slot, *message);
        } else if (stage_ == HostStage::MATCH_OVER) {
            match_over_message(slot, *message);
        } else {
            lobby_message(slot, *message);
        }
    }
}

void Host::connection_lost(std::size_t slot) {
    Slot& gone = slots_.at(slot);
    if (gone.step == SlotStep::FREE) {
        return;
    }

    gone.lost = true;
}

void Host::tick(Milliseconds now) {
    now_ = now;
    for (std::size_t slot = 0; slot < HOST_SLOTS; ++slot) {
        const Slot& each = slots_.at(slot);
        if (each.step == SlotStep::GREETED && !each.lost && now >= each.greeted_at &&
            static_cast<std::uint64_t>(now) - static_cast<std::uint64_t>(each.greeted_at) >=
                static_cast<std::uint64_t>(GREETING_TIMEOUT)) {
            refuse(slot, Opcode::WRONG_PROTOCOL);
            close(slot);
        }
    }
}

void Host::pass(const std::array<std::size_t, HOST_SLOTS>& unsent) {
    if (stage_ == HostStage::END_SCREEN || stage_ == HostStage::MATCH_OVER) {
        round_pass(unsent);
        return;
    }

    if (stage_ != HostStage::LOBBY) {
        return;
    }

    for (std::size_t slot = 0; slot < HOST_SLOTS; ++slot) {
        Slot& each = slots_.at(slot);
        if (each.lost || each.step == SlotStep::CLOSED) {
            if (each.row >= 0) {
                leave(slot);
            }

            each.step = SlotStep::FREE;
            each.lost = false;
            each.outgoing.clear();
            continue;
        }

        // A piece once the connection has sent everything.
        if (each.step == SlotStep::LOBBY && unsent.at(slot) == 0 && each.outgoing.empty()) {
            send_map_piece(slot);
        }
    }
}

std::vector<std::uint8_t> Host::take_outgoing(std::size_t slot) { return std::exchange(slots_.at(slot).outgoing, {}); }

std::vector<LobbyTeam> Host::teams() const {
    std::vector<LobbyTeam> active;

    for (std::size_t slot = 0; slot < TEAM_SLOTS; ++slot) {
        if (team_active(teams_.at(slot))) {
            active.push_back({.slot = slot, .data = teams_.at(slot)});
        }
    }

    return active;
}

void Host::send(std::size_t slot, std::span<const std::uint8_t> message) {
    const auto frame = framing::frame(framing::Channel::LOBBY, message);
    Slot& to = slots_.at(slot);
    to.outgoing.insert(to.outgoing.end(), frame.begin(), frame.end());
}

// A slot that is up and in the lobby.
bool Host::in_lobby(std::size_t slot) const { return slots_.at(slot).step == SlotStep::LOBBY && !slots_.at(slot).lost; }

void Host::send_all(std::span<const std::uint8_t> message) {
    for (std::size_t slot = 0; slot < HOST_SLOTS; ++slot) {
        if (in_lobby(slot)) {
            send(slot, message);
        }
    }
}

void Host::send_others(std::span<const std::uint8_t> message, std::size_t except) {
    for (std::size_t slot = 0; slot < HOST_SLOTS; ++slot) {
        if (slot != except && in_lobby(slot)) {
            send(slot, message);
        }
    }
}

void Host::close(std::size_t slot) { slots_.at(slot).step = SlotStep::CLOSED; }

void Host::join_message(std::size_t slot, std::span<const std::uint8_t> message) {
    if (message.size() < OPCODE_SIZE) {
        close(slot);
        return;
    }

    const Opcode opcode = opcode_of(message).value();
    if (slots_.at(slot).step == SlotStep::GREETED) {
        // The rules must be agreed before any ordinary join message can
        // advance the slot or reset its greeting deadline.
        if (opcode == Opcode::WORMHEAD_ANSWER) {
            take_wormhead_answer(slot, message);
        } else if (opcode == Opcode::JOIN) {
            close(slot);
        }

        return;
    }

    switch (opcode) {
    case Opcode::JOIN:
        take_join(slot, message);
        break;
    case Opcode::PLAYER_INFO:
        take_player_info(slot, message);
        break;
    case Opcode::PASSWORD:
        take_password(slot, message);
        break;
    case Opcode::CHALLENGE_ANSWER:
        // Never asked for (see host.hh): as an answer out of turn.
        slots_.at(slot).step = SlotStep::JOINING;
        close(slot);
        break;
    case Opcode::PING:
        refuse(slot, Opcode::WRONG_PROTOCOL);
        break;
    default:
        break;
    }
}

bool Host::full() const { return players_ >= options_.max_players; }

// LABEL_130: the step goes back to 0 and the answer goes out.
void Host::refuse(std::size_t slot, Opcode answer) {
    slots_.at(slot).step = SlotStep::JOINING;
    send(slot, bare(answer));
}

void Host::turn_away(std::size_t slot, Opcode answer, Refusal refusal, std::string_view nick) {
    refuse(slot, answer);
    remember_refused(slot, refusal, nick);
}

void Host::remember_refused(std::size_t slot, Refusal refusal, std::string_view nick) {
    refused_.push_back({.nick = nick_allowed(nick) ? std::string(nick) : std::string(),
                        .address = slots_.at(slot).address,
                        .refusal = refusal});

    if (refused_.size() > MAX_REFUSED_PLAYERS) {
        refused_.pop_front();
    }
}

std::vector<RefusedPlayer> Host::take_refused() {
    std::vector<RefusedPlayer> taken(std::make_move_iterator(refused_.begin()),
                                     std::make_move_iterator(refused_.end()));
    refused_.clear();
    return taken;
}

void Host::take_join(std::size_t slot, std::span<const std::uint8_t> message) {
    Slot& joining = slots_.at(slot);
    const auto read = read_join_request(message);

    // An older build's 84 bytes are taken at any step.
    if (!read || (read->versions && joining.step != SlotStep::JOINING)) {
        close(slot);
        return;
    }

    const JoinRequest& join = *read;
    const std::string_view nick = join.nick ? std::string_view(*join.nick) : std::string_view();
    if (join.versions) {
        const std::uint32_t first = join.versions->front();
        joining.version =
            first >= FIRST_VERSION_BASE ? static_cast<std::int32_t>(first - FIRST_VERSION_BASE) : UNVERSIONED;
    } else {
        joining.version = OLD_BUILD_VERSION;
    }

    if (full()) {
        turn_away(slot, Opcode::GAME_FULL, Refusal::GAME_FULL, nick);
        return;
    }

    const bool named = joining.version >= GAME_ID_VERSION || options_.wormnet || join.game_id[0] != 0;
    if (named && !same_game_id(join, options_.game_id)) {
        joining.step = SlotStep::JOINING;
        send(slot, bare(Opcode::WRONG_GAME_ID));
        send(slot, bare(Opcode::GAME_FULL));
        remember_refused(slot, Refusal::WRONG_GAME_ID, nick);
        return;
    }

    const bool nick_taken = join.nick && std::ranges::any_of(rows_, [&join](const PlayerRow& player) {
                                return row_present(player) && row_text(player, row::NICK) == *join.nick;
                            });

    if (!join.nick || !nick_allowed(*join.nick) || nick_taken) {
        turn_away(slot, Opcode::NICK_REFUSED, nick_taken ? Refusal::NICK_TAKEN : Refusal::NICK_NOT_VALID, nick);
        return;
    }

    joining.nick = *join.nick;

    if (joining.version < OLDEST_CLIENT_VERSION) {
        close(slot);
        remember_refused(slot, Refusal::TOO_OLD, nick);
        return;
    }

    // WORMHEAD's own: a game with WORMHEAD rules greets the player with them
    // first, and goes on once the player answers.
    if (!options_.wormhead_rules.empty()) {
        const auto greeting = wormhead_greeting(options_.wormhead_rules);
        if (!greeting) {
            refuse(slot, Opcode::WRONG_PROTOCOL);
            close(slot);
            return;
        }

        joining.step = SlotStep::GREETED;
        joining.greeted_at = now_;
        joining.rules_changed = false;
        joining.pending_rules_acks = 0;
        send(slot, *greeting);
        return;
    }

    admit(slot);
}

void Host::admit(std::size_t slot) {
    if (options_.password) {
        slots_.at(slot).step = SlotStep::PASSWORD;
        send(slot, bare(Opcode::PASSWORD_REQUIRED));
        return;
    }

    accept_join(slot);
}

// WORMHEAD's own: the bare answer to the greeting lets the join go on.
void Host::take_wormhead_answer(std::size_t slot, std::span<const std::uint8_t> message) {
    if (message.size() == OPCODE_SIZE) {
        admit(slot);
    } else {
        refuse(slot, Opcode::WRONG_PROTOCOL);
        close(slot);
    }
}

void Host::accept_join(std::size_t slot) {
    slots_.at(slot).step = SlotStep::ACCEPTED;
    send(slot, accepted(ACCEPTED_VERSION));
}

void Host::take_password(std::size_t slot, std::span<const std::uint8_t> message) {
    const auto password = read_password_answer(message);
    if (!password) {
        close(slot);
        return;
    }

    if (full()) {
        turn_away(slot, Opcode::GAME_FULL, Refusal::GAME_FULL, slots_.at(slot).nick);
        return;
    }

    if (slots_.at(slot).step != SlotStep::PASSWORD) {
        close(slot);
        return;
    }

    // Only a host with a password asks for one.
    if (password->has_value() && **password == options_.password.value()) {
        accept_join(slot);
        return;
    }

    turn_away(slot, Opcode::WRONG_PASSWORD, Refusal::WRONG_PASSWORD, slots_.at(slot).nick);
}

void Host::take_player_info(std::size_t slot, std::span<const std::uint8_t> message) {
    const auto read = read_joining_player(message);
    if (!read) {
        close(slot);
        return;
    }

    if (full()) {
        turn_away(slot, Opcode::GAME_FULL, Refusal::GAME_FULL, slots_.at(slot).nick);
        return;
    }

    Slot& joining = slots_.at(slot);
    if (joining.step != SlotStep::ACCEPTED) {
        close(slot);
        return;
    }

    JoiningPlayer player = *read;
    player.blob = host_version_blob(player.blob, joining.version, joining.address);

    // The checks for a free row, then the first free row of rows 0-6 (there is
    // one for each of the six slots).
    const bool same_nick = player.nick && *player.nick == joining.nick;
    const bool flag_valid = player.flag >= LOWEST_FLAG && player.flag <= HIGHEST_FLAG;
    const bool nick_taken = std::ranges::any_of(rows_, [&joining](const PlayerRow& row_bytes) {
        return row_present(row_bytes) && row_text(row_bytes, row::NICK) == joining.nick;
    });

    if (!same_nick || !flag_valid || !player.league || nick_taken) {
        turn_away(slot, Opcode::NICK_REFUSED, nick_taken ? Refusal::NICK_TAKEN : Refusal::PLAYER_NOT_VALID,
                  joining.nick);
        return;
    }

    const auto free_row = std::ranges::find_if_not(rows_, row_present);

    welcome(slot, player, static_cast<std::size_t>(free_row - rows_.begin()));
}

// The welcome, once the player has a row.
void Host::welcome(std::size_t slot, const JoiningPlayer& player, std::size_t row) {
    Slot& joining = slots_.at(slot);
    PlayerRow& added = rows_.at(row);
    added = {};
    put_text(std::span(added).subspan(row::NICK), player.nick.value());
    const auto blob_end = std::ranges::find(player.blob, std::uint8_t{0});
    std::copy(player.blob.begin(), blob_end, added.begin() + row::BLOB);
    put_text(std::span(added).subspan(row::LEAGUE), player.league.value());
    put_machine(added, static_cast<std::int16_t>(slot));
    put_flag(added, player.flag);
    added[row::PRESENT] = 1;
    added[row::LOADED] = 1;
    added[row::LEAGUE_BYTE] = player.league_byte;
    ++players_;
    joining.row = static_cast<std::int32_t>(row);

    PlayerList list{.own_row = joining.row,
                    .rows = rows_,
                    .players = static_cast<std::uint8_t>(players_),
                    .unknown_1 = 0,
                    .teams = static_cast<std::uint8_t>(team_total_)};
    send(slot, player_list(list));

    for (std::size_t index = 0; index < TEAM_SLOTS; ++index) {
        if (!team_active(teams_.at(index))) {
            continue;
        }

        send(slot, team_message({.slot = static_cast<std::int32_t>(index), .team = teams_.at(index)}));
    }

    if (options_.scheme.builtin < 0 || options_.scheme.modified) {
        send_scheme(slot);
    } else {
        send(slot, builtin_scheme(options_.scheme.builtin));
        unready_host();
    }

    send_map(slot);
    if (joining.rules_changed) {
        joining.rules_changed = false;
        send(slot, wormhead_rules_update(options_.wormhead_rules).value());
        await_rules_answer(joining);
    }

    send_all(player_joined({.nick = player.nick.value(),
                            .blob = player.blob,
                            .flag = player.flag,
                            .machine = static_cast<std::int8_t>(slot),
                            .league = player.league.value(),
                            .league_byte = player.league_byte}));
    joining.step = SlotStep::LOBBY;
    clear_ready();
}

// The scheme, at the length the player's build reads (its 228 bytes for a
// build under -1 go to no player the host takes).
void Host::send_scheme(std::size_t slot) {
    const Slot& to = slots_.at(slot);
    const VersionRecord record = decode_version_info(
        std::span(rows_.at(static_cast<std::size_t>(to.row))).subspan(row::BLOB, VERSION_BLOB_SIZE));
    // WA.exe's unsigned compare of tag0 - 1026, wrapping as the 32-bit
    // difference does.
    const bool short_extended =
        static_cast<std::uint32_t>(record.tag0) - static_cast<std::uint32_t>(SHORT_EXTENDED_LOW) < SHORT_EXTENDED_COUNT;
    std::size_t length = OLD_SCHEME_LENGTH;
    if (to.version >= FULL_SCHEME_VERSION && short_extended) {
        length = SHORT_EXTENDED_LENGTH;
    } else if (to.version >= FULL_SCHEME_VERSION) {
        const auto defaults = schemes_->default_extended();
        const auto extended = std::span(options_.scheme.body).subspan(SCHEME_EXTENDED_OFFSET);

        for (std::size_t option = SCHEME_EXTENDED_SIZE - 1; option >= FIRST_COMPARED_EXTENDED; --option) {
            if (extended[option] != defaults.at(option)) {
                length = SCHEME_LENGTH_BASE + option;
                break;
            }
        }
    }

    auto message = scheme_message(options_.scheme.builtin, options_.scheme.modified ? 1 : 0, options_.scheme.body);
    message.resize(length);
    send(slot, message);
}

// The map. Every player the host takes is logic version 59 or newer, so a file
// of kind -2 (taken from 43) and the pieces (from 5) go to them all.
void Host::send_map(std::size_t slot) {
    Slot& to = slots_.at(slot);
    const HostedMap& map = options_.map;
    if (map.named) {
        send(slot, map_descriptor(*map.named));
        return;
    }

    const bool player_takes = takes(to.version, map.oldest_version);
    if (map.file.size() > MAP_PIECE_SIZE && player_takes) {
        to.map_offset = 0;
        pieces_ = map.file;
        // The first team's worm count, unchanged.
        const auto first = std::ranges::find_if(teams_, team_active);
        if (to.version < PIECE_UNREADY_VERSION && first != teams_.end()) {
            const auto team_slot = static_cast<std::uint32_t>(first - teams_.begin());
            send(slot, team_step(Opcode::TEAM_WORMS, {.slot = team_slot, .step = 0}));
        }

        return;
    }

    to.map_offset = -1;

    if (player_takes) {
        send(slot, map_file(map.file));
    } else if (!map.fallback.empty()) {
        send(slot, map_file(map.fallback));
    }
}

// The next piece of the map file, from the file the last pieces started with.
// A slot keeps its next piece when its player leaves; a new player's next
// piece past that file (the game sends unset bytes) ends the pieces.
void Host::send_map_piece(std::size_t slot) {
    Slot& to = slots_.at(slot);
    if (to.map_offset < 0) {
        return;
    }

    const auto& file = pieces_;
    const auto offset = static_cast<std::size_t>(to.map_offset);
    if (offset >= file.size()) {
        to.map_offset = -1;
        return;
    }

    const std::size_t length = std::min(MAP_PIECE_SIZE, file.size() - offset);
    const auto piece = std::span(file).subspan(offset, length);
    send(slot, map_chunk(static_cast<std::int32_t>(file.size()), static_cast<std::int32_t>(offset), piece));
    const std::size_t next = offset + length;
    to.map_offset = next >= file.size() ? -1 : static_cast<std::int64_t>(next);
}

// A lobby message from a slot's player, by opcode.
void Host::lobby_message(std::size_t slot, std::span<const std::uint8_t> message) {
    if (message.size() < OPCODE_SIZE) {
        return;
    }

    switch (opcode_of(message).value()) {
    case Opcode::CHAT:
        take_chat(slot, message);
        break;
    case Opcode::READY:
        take_ready(slot, message);
        break;
    case Opcode::TEAM_REMOVED:
        take_team_removed(slot, message);
        break;
    case Opcode::TEAM_ADDED:
        take_team_added(slot, message);
        break;
    case Opcode::WORMHEAD_RULES_ANSWER:
        take_wormhead_rules_answer(slot, message);
        break;
    default:
        break;
    }
}

// WORMHEAD's own: a joined client acknowledges one mid-lobby rules update.
void Host::take_wormhead_rules_answer(std::size_t slot, std::span<const std::uint8_t> message) {
    Slot& from = slots_.at(slot);
    if (message.size() != OPCODE_SIZE || from.pending_rules_acks == 0) {
        return;
    }

    --from.pending_rules_acks;
    from.rules_silent_since = now_;
}

// Opcode 0: a line from the player whose row the slot has, relayed with its
// last byte zeroed.
void Host::take_chat(std::size_t slot, std::span<const std::uint8_t> message) {
    if (message.size() < CHAT_SIZE) {
        return;
    }

    std::vector<std::uint8_t> relayed(message.begin(), message.end());
    relayed.back() = 0;
    const ChatLine line = read_chat(relayed).value();
    const Slot& from = slots_.at(slot);
    if (line.from != row_text(rows_.at(static_cast<std::size_t>(from.row)), row::NICK)) {
        return;
    }

    if (line.type == "GLB") {
        if (line.to == "ALL") {
            send_others(relayed, slot);
            remember(line);
        }
    } else if (line.type == "SYS") {
        if (line.to == "ALL" && line.text.starts_with(line.from + " ")) {
            send_others(relayed, slot);
            remember(line);
        }
    } else if (line.type == "PRV") {
        const auto target = std::ranges::find_if(rows_, [&line](const PlayerRow& player) {
            return row_present(player) && row_text(player, row::NICK) == line.to;
        });

        if (target == rows_.begin()) {
            remember(line);
        } else if (target != rows_.end()) {
            const auto machine = static_cast<std::size_t>(machine_of(*target));
            if (!slots_.at(machine).lost) {
                send(machine, relayed);
            }
        }
    }
}

void Host::remember(const ChatLine& line) {
    chat_.push_back(line);

    if (chat_.size() > MAX_CHAT_LINES) {
        chat_.pop_front();
    }
}

// Opcode 15: a row of the slot's, once the map file is all sent.
void Host::take_ready(std::size_t slot, std::span<const std::uint8_t> message) {
    if (message.size() < READY_SIZE || slots_.at(slot).map_offset >= 0) {
        return;
    }

    const auto flag = read_ready_flag(message).value();
    const auto row = static_cast<std::uint32_t>(flag.row);
    if (row >= PLAYER_ROWS) {
        return;
    }

    // An empty row's machine is 0, the first connection's slot.
    PlayerRow& player = rows_.at(row);
    if (!row_present(player) || machine_of(player) != static_cast<std::int16_t>(slot)) {
        return;
    }

    if (flag.ready != 0 && slots_.at(slot).pending_rules_acks > 0) {
        return;
    }

    player[row::READY] = message[HEADER_SIZE];
    send_all(echoed(message, READY_SIZE));
}

// Opcode 16: one of the slot's player's teams, by name.
void Host::take_team_removed(std::size_t slot, std::span<const std::uint8_t> message) {
    const auto name = read_team_removed(message);
    if (!name) {
        return;
    }

    const auto found = std::ranges::find_if(
        teams_, [&name](const TeamData& data) { return team_active(data) && team_name(data) == *name; });
    if (found == teams_.end() || signed_byte((*found)[team::OWNER]) != slots_.at(slot).row) {
        return;
    }

    remove_team(static_cast<std::size_t>(found - teams_.begin()));
    clear_ready();
    send_all(echoed(message, TEAM_REMOVED_SIZE));
}

// Opcode 26: a team of the slot's player, in the first free slot.
void Host::take_team_added(std::size_t slot, std::span<const std::uint8_t> message) {
    const auto added = read_team_added(message);
    if (!added || added->owner != slots_.at(slot).row) {
        return;
    }

    // The handler's second refusal, more than 6 teams, cannot hold while a
    // team slot is free.
    const auto free_slot = std::ranges::find_if_not(teams_, team_active);
    if (free_slot == teams_.end()) {
        send(slot, bare(Opcode::TEAM_REFUSED));
        return;
    }

    if (std::ranges::any_of(
            teams_, [&added](const TeamData& data) { return team_active(data) && team_name(data) == added->name; })) {
        return;
    }

    clear_ready();
    *free_slot = team_from_added(message, colour_for(message[HEADER_SIZE]), new_team_worms());
    ++team_total_;
    send_all(echoed(message, TEAM_ADDED_SIZE));
}

// The colour of the owner's first team, else the first free one for a team
// going into a free slot.
std::int8_t Host::colour_for(std::uint8_t owner) const {
    const auto same_owner = std::ranges::find_if(
        teams_, [owner](const TeamData& data) { return team_active(data) && data[team::OWNER] == owner; });
    if (same_owner != teams_.end()) {
        return signed_byte((*same_owner)[team::COLOUR]);
    }

    // Five teams at most are in, so one of the six colours is free.
    std::array<bool, LAST_COLOUR + 1> used{};

    for (const TeamData& data : teams_) {
        if (team_active(data)) {
            used.at(data[team::COLOUR]) = true;
        }
    }

    return static_cast<std::int8_t>(std::ranges::find(used, false) - used.begin());
}

// The host's setting's worms, 3 for 0 or -1.
std::uint8_t Host::new_team_worms() const {
    const std::int32_t worms =
        options_.team_worms == 0 || options_.team_worms == -1 ? DEFAULT_TEAM_WORMS : options_.team_worms;
    return static_cast<std::uint8_t>(worms);
}

// The pass's leaving player: the row out with its teams, the others told, the
// host's ready flag taken back, every ready flag cleared.
void Host::leave(std::size_t slot) {
    Slot& gone = slots_.at(slot);
    const auto row = static_cast<std::size_t>(gone.row);
    gone.row = -1;
    drop_row(row);
    send_all(player_left(static_cast<std::int32_t>(row)));
    unready_host();
    clear_ready();
}

// A row's leaving: the row's teams out, the row cleared, the players counted
// down.
void Host::drop_row(std::size_t row) {
    for (std::size_t index = 0; index < TEAM_SLOTS; ++index) {
        if (team_active(teams_.at(index)) &&
            signed_byte(teams_.at(index)[team::OWNER]) == static_cast<std::int8_t>(row)) {
            remove_team(index);
        }
    }

    rows_.at(row) = {};
    --players_;
}

// The host's ready button: taken only with a team in, in the lobby, and on the
// end screen once every row is back.
bool Host::can_press_ready() const {
    if (team_total_ == 0) {
        return false;
    }

    return stage_ == HostStage::LOBBY || (stage_ == HostStage::END_SCREEN && everyone_back() && next_round_shows());
}

void Host::press_ready() {
    if (!can_press_ready()) {
        return;
    }

    std::uint8_t& ready = rows_[0][row::READY];
    ready ^= 1U;
    send_all(ready_flag({.ready = ready, .row = 0}));
}

// The host's ready flag taken back, and the players told.
void Host::unready_host() {
    if (rows_[0][row::READY] == 0) {
        return;
    }

    rows_[0][row::READY] = 0;
    send_all(ready_flag({.ready = 0, .row = 0}));
}

void Host::clear_ready() {
    for (PlayerRow& player : rows_) {
        player[row::READY] = 0;
    }
}

// Every back byte cleared and the host's own row back, as the lobby's
// constructor and the end screen leave them.
void Host::clear_back() {
    for (PlayerRow& player : rows_) {
        player[row::LOADED] = 0;
    }

    rows_[0][row::LOADED] = 1;
}

// A team's removal: the owner's row counts one team less (a byte the host
// never counts up for its players' teams).
void Host::remove_team(std::size_t index) {
    TeamData& removed = teams_.at(index);
    --rows_.at(removed[team::OWNER])[row::TEAM_COUNT];

    removed = {};
    --team_total_;
}

bool Host::team_in(std::size_t team_slot) const {
    return stage_ == HostStage::LOBBY && team_slot < TEAM_SLOTS && team_active(teams_.at(team_slot));
}

bool Host::row_in(std::size_t row) const {
    return stage_ == HostStage::LOBBY && row > 0 && row < PLAYER_ROWS && row_present(rows_.at(row));
}

// A team from the host's own store. The team as a client builds it from the
// message is the team the host builds from the store, field by field.
bool Host::bring_team(std::uint8_t place, const StoredTeam& team) {
    const auto free_slot = std::ranges::find_if_not(teams_, team_active);
    if (stage_ != HostStage::LOBBY || free_slot == teams_.end() || team[stored::CPU_LEVEL] != 0) {
        return false;
    }

    const auto message = lobby::bring_team(0, place, team);
    const TeamData brought = team_from_added(message, colour_for(0), new_team_worms());
    if (std::ranges::any_of(teams_, [&brought](const TeamData& data) {
            return team_active(data) && team_name(data) == team_name(brought);
        })) {
        return false;
    }

    clear_ready();
    *free_slot = brought;
    ++team_total_;
    send_all(message);
    return true;
}

// The message as a player's taking back (22 bytes).
bool Host::take_out_team(std::size_t team_slot) {
    if (!team_in(team_slot)) {
        return false;
    }

    clear_ready();
    const auto message = take_back_team(team_name(teams_.at(team_slot)));
    remove_team(team_slot);
    send_all(message);
    return true;
}

void Host::kick(std::size_t row) {
    if (stage_ != HostStage::LOBBY || row == 0 || row >= PLAYER_ROWS) {
        return;
    }

    clear_ready();

    if (!row_present(rows_.at(row))) {
        return;
    }

    const auto machine = static_cast<std::size_t>(machine_of(rows_.at(row)));
    send(machine, bare(Opcode::GAME_CLOSED));
    close(machine);
}

// A team's colour: this team only, in a lobby that is not ranked and has no
// 1.0 player.
void Host::step_colour(std::size_t team_slot, std::int32_t step, bool wrap) {
    if (!team_in(team_slot)) {
        return;
    }

    std::uint8_t& colour = teams_.at(team_slot)[team::COLOUR];
    const std::int32_t end = step <= 0 ? 0 : static_cast<std::int32_t>(LAST_COLOUR);
    if (!wrap && colour == end) {
        return;
    }

    std::int32_t stepped = colour + step;
    if (stepped < 0) {
        stepped = static_cast<std::int32_t>(LAST_COLOUR);
    } else if (stepped > static_cast<std::int32_t>(LAST_COLOUR)) {
        stepped = 0;
    }

    colour = static_cast<std::uint8_t>(stepped);
    clear_ready();
    send_all(team_step(Opcode::TEAM_COLOUR, {.slot = static_cast<std::uint32_t>(team_slot), .step = step}));
}

void Host::step_handicap(std::size_t team_slot, std::int32_t step, bool wrap) {
    if (!team_in(team_slot)) {
        return;
    }

    std::uint8_t& handicap = teams_.at(team_slot)[team::HANDICAP];
    const std::int32_t end = step > 0 ? HIGHEST_HANDICAP : LOWEST_HANDICAP;
    if (!wrap && signed_byte(handicap) == end) {
        return;
    }

    std::int32_t stepped = signed_byte(handicap) + step;
    if (stepped < LOWEST_HANDICAP) {
        stepped = HIGHEST_HANDICAP;
    } else if (stepped > HIGHEST_HANDICAP) {
        stepped = LOWEST_HANDICAP;
    }

    handicap = static_cast<std::uint8_t>(stepped);
    clear_ready();
    send_all(team_step(Opcode::TEAM_HANDICAP, {.slot = static_cast<std::uint32_t>(team_slot), .step = step}));
}

// A team's worms. Every player the host takes shows more than 18 worms.
void Host::step_worms(std::size_t team_slot, std::int32_t step) {
    if (!team_in(team_slot)) {
        return;
    }

    std::uint8_t& worms = teams_.at(team_slot)[team::WORMS];
    const std::int32_t stepped = worms + step;
    std::int32_t lobby_worms = 0;

    for (const TeamData& data : teams_) {
        lobby_worms += team_active(data) ? data[team::WORMS] : 0;
    }

    if (stepped < FEWEST_WORMS || stepped > MOST_WORMS || lobby_worms + step > MOST_LOBBY_WORMS) {
        return;
    }

    worms = static_cast<std::uint8_t>(stepped);
    send_all(team_step(Opcode::TEAM_WORMS, {.slot = static_cast<std::uint32_t>(team_slot), .step = step}));
    clear_ready();
}

// The scheme options the host screen changes (each marks the scheme changed).
bool Host::set_option(Opcode which, std::uint8_t value, std::optional<std::int32_t> oldest_version) {
    const auto offset = option_offset(which);
    if (stage_ != HostStage::LOBBY || options_.scheme_locked || !offset) {
        return false;
    }

    options_.scheme.body.at(*offset) = value;

    if (oldest_version && (which == Opcode::WORM_SELECT || which == Opcode::NUMBER_OF_WINS)) {
        options_.scheme.oldest_version = *oldest_version;
    }

    options_.scheme.modified = true;
    clear_ready();
    send_all(host_option(which, value));
    return true;
}

// A built-in scheme or a file, then the scheme to every player at its length.
bool Host::set_scheme(const HostedScheme& scheme) {
    if (stage_ != HostStage::LOBBY || options_.scheme_locked) {
        return false;
    }

    take_scheme(scheme);
    return true;
}

// The scheme kept and sent to every player in the lobby, every ready flag
// cleared.
void Host::take_scheme(const HostedScheme& scheme) {
    options_.scheme = scheme;

    if (scheme.builtin >= 0 && !scheme.modified) {
        send_all(builtin_scheme(scheme.builtin));
    } else {
        for (std::size_t slot = 0; slot < HOST_SLOTS; ++slot) {
            if (in_lobby(slot)) {
                send_scheme(slot);
            }
        }
    }

    clear_ready();
}

// The map, to every player, and the map library's choice for a map of the
// library.
void Host::set_map(HostedMap map) {
    if (stage_ != HostStage::LOBBY) {
        return;
    }

    options_.map = std::move(map);
    clear_ready();

    for (std::size_t slot = 0; slot < HOST_SLOTS; ++slot) {
        if (in_lobby(slot)) {
            send_map(slot);
        }
    }
}

bool Host::set_wormhead_rules(std::vector<std::uint8_t> rules) {
    if (stage_ != HostStage::LOBBY || options_.scheme_locked || options_.wormhead_rules.empty()) {
        return false;
    }

    const auto update = wormhead_rules_update(rules);
    if (!update) {
        return false;
    }

    if (rules == options_.wormhead_rules) {
        return true;
    }

    options_.wormhead_rules = std::move(rules);

    for (std::size_t slot = 0; slot < HOST_SLOTS; ++slot) {
        if (in_lobby(slot)) {
            send(slot, *update);
            await_rules_answer(slots_.at(slot));
        } else if (slots_.at(slot).step == SlotStep::GREETED || slots_.at(slot).step == SlotStep::PASSWORD ||
                   slots_.at(slot).step == SlotStep::ACCEPTED) {
            slots_.at(slot).rules_changed = true;
        }
    }

    clear_ready();
    return true;
}

bool Host::set_scheme_with_rules(const HostedScheme& scheme, std::vector<std::uint8_t> rules) {
    // The rules are refused wherever a scheme alone would be, so one answer
    // stands for both.
    if (!set_wormhead_rules(std::move(rules))) {
        return false;
    }

    take_scheme(scheme);
    return true;
}

void Host::say(std::string_view line) {
    if (!chat_open()) {
        return;
    }

    const auto message = lobby::chat(line);
    send_all(message);
    remember(read_chat(message).value());
}

void Host::say_to(std::size_t row, std::string_view line) {
    if (!row_in(row)) {
        return;
    }

    send(static_cast<std::size_t>(machine_of(rows_.at(row))), lobby::chat(line));
}

void Host::await_rules_answer(Slot& slot) {
    if (slot.pending_rules_acks == 0) {
        slot.rules_silent_since = now_;
    }

    ++slot.pending_rules_acks;
}

std::vector<std::size_t> Host::rows_late_with_rules() const {
    std::vector<std::size_t> rows;
    for (std::size_t slot = 0; slot < HOST_SLOTS; ++slot) {
        const Slot& each = slots_.at(slot);
        if (in_lobby(slot) && each.pending_rules_acks > 0 && now_ >= each.rules_silent_since &&
            static_cast<std::uint64_t>(now_) - static_cast<std::uint64_t>(each.rules_silent_since) >=
                static_cast<std::uint64_t>(RULES_ANSWER_GRACE)) {
            rows.push_back(static_cast<std::size_t>(each.row));
        }
    }

    std::ranges::sort(rows);
    return rows;
}

bool Host::has_pending_rules_acks() const {
    for (std::size_t slot = 0; slot < HOST_SLOTS; ++slot) {
        if (in_lobby(slot) && slots_.at(slot).pending_rules_acks > 0) {
            return true;
        }
    }

    return false;
}

// Whether the lobby can start. Every row is loaded in the lobby (a player
// joins loaded, and the lobby comes back only with every row back), and every
// team's owner is in, so a row with a team and an alliance are there whenever
// a team is.
Readiness Host::readiness() const {
    if (team_total_ == 0 || has_pending_rules_acks()) {
        return Readiness::CANNOT_START;
    }

    bool all_ready = true;

    for (const PlayerRow& player : rows_) {
        if (row_present(player) && player[row::READY] == 0) {
            if (players_ > 1) {
                return Readiness::CANNOT_START;
            }

            all_ready = false;
        }
    }

    return all_ready ? Readiness::EVERYONE_READY : Readiness::HOST_ALONE_UNREADY;
}

// The start button's plan, over rows 1-12.
StartPlan Host::start_plan() const {
    StartPlan plan{.readiness = readiness(), .logic_version = 0, .blocked = {}, .version_conflict = false};
    std::int32_t oldest = HOST_VERSION;
    bool at_conflict = false;
    bool under_conflict = false;

    for (std::size_t row = 1; row < PLAYER_ROWS; ++row) {
        const PlayerRow& player = rows_.at(row);
        if (!row_present(player)) {
            continue;
        }

        const std::int32_t version = slots_.at(static_cast<std::size_t>(machine_of(player))).version;
        oldest = std::min(oldest, version);
        at_conflict = at_conflict || version == CONFLICT_VERSION;
        under_conflict = under_conflict || version < CONFLICT_VERSION;
        const bool map = !takes(version, options_.map.oldest_version);
        const bool scheme = !takes(version, options_.scheme.oldest_version);
        if (map || scheme) {
            plan.blocked.push_back({.row = row, .map = map, .scheme = scheme});
        }
    }

    if (oldest >= FIRST_SHIFTED_VERSION && oldest <= LAST_SHIFTED_VERSION) {
        oldest -= SHIFTED_VERSIONS;
    }

    plan.logic_version = played_version(oldest);
    plan.version_conflict = at_conflict && under_conflict;

    if (!plan.version_conflict && oldest >= CONFLICT_VERSION && oldest <= LAST_LASER_VERSION &&
        laser_sight(options_.scheme.body)) {
        plan.logic_version = LASER_FALLBACK_VERSION;
    }

    return plan;
}

// The start. Every player is 59 or newer, so the game plays 59 or newer and a
// slot not in the lobby is closed.
bool Host::start(std::int32_t seed) {
    const StartPlan plan = start_plan();
    if (stage_ != HostStage::LOBBY || !plan.can_start()) {
        return false;
    }

    // The scheme first, and the player's own ready flag.
    if (plan.logic_version < OLD_SCHEME_VERSION && old_builds_lack(options_.scheme.body)) {
        for (std::size_t slot = 0; slot < HOST_SLOTS; ++slot) {
            const Slot& old = slots_.at(slot);
            if (in_lobby(slot) && old.version < OLD_SCHEME_VERSION) {
                send_scheme(slot);
                send(slot, ready_flag({.ready = 1, .row = old.row}));
            }
        }
    }

    send_all(start_game({.seed = seed, .logic_version = plan.logic_version}));

    for (std::size_t slot = 0; slot < HOST_SLOTS; ++slot) {
        const SlotStep step = slots_.at(slot).step;
        if (step == SlotStep::JOINING || step == SlotStep::GREETED || step == SlotStep::PASSWORD ||
            step == SlotStep::ACCEPTED) {
            close(slot);
        }
    }

    stage_ = HostStage::PLAYING;
    logic_version_ = plan.logic_version;
    round_alliances_ = alliances();
    return true;
}

framing::Receiver Host::hand_over(std::size_t slot) {
    return std::exchange(slots_.at(slot).receiver, framing::Receiver(framing::Channel::LOBBY));
}

void Host::take_back(std::size_t slot, framing::Receiver stream) {
    if (stage_ != HostStage::PLAYING) {
        return;
    }

    stream.set_channel(framing::Channel::LOBBY);
    slots_.at(slot).receiver = std::move(stream);
}

// After the round: the match's winner on the lobby's teams, then the screen's
// opening (the end screen, the match-over screen, or the end screen itself
// when it stays).
void Host::round_played(const RoundOver& over) {
    if (stage_ != HostStage::PLAYING) {
        return;
    }

    if (over.end == RoundEnd::UNFINISHED) {
        close_all();
        return;
    }

    if (over.counted) {
        for (TeamData& data : teams_) {
            if (team_active(data) && std::int32_t{data[team::COLOUR]} == over.winner_alliance) {
                ++data[team::WINS];
            }
        }
    }

    clear_back();

    if (over.end == RoundEnd::NEXT_ROUND) {
        stage_ = HostStage::END_SCREEN;
        // After every round, the first one too.
        clear_ready();
    } else {
        stage_ = HostStage::MATCH_OVER;
    }

    calling_back_ = true;

    for (std::size_t slot = 0; slot < HOST_SLOTS; ++slot) {
        if (in_lobby(slot)) {
            drain(slot);
        }
    }
}

bool Host::everyone_back() const {
    return std::ranges::all_of(
        rows_, [](const PlayerRow& player) { return !row_present(player) || player[row::LOADED] != 0; });
}

// The call back, every 2 s
bool Host::return_call() {
    if (!calling_back_) {
        return false;
    }

    if (everyone_back()) {
        calling_back_ = false;
        return false;
    }

    send_all(word_message(Opcode::RETURN_CALL, 0));
    return true;
}

// RETURNED and QUITTING, then the base handler (chat and READY).
void Host::end_screen_message(std::size_t slot, std::span<const std::uint8_t> message) {
    if (message.size() < OPCODE_SIZE) {
        return;
    }

    switch (opcode_of(message).value()) {
    case Opcode::RETURNED:
        take_returned(message);
        break;
    case Opcode::QUITTING:
        slots_.at(slot).quitting = true;
        send(slot, word_message(Opcode::QUIT_TAKEN, 0));
        break;
    case Opcode::CHAT:
        take_chat(slot, message);
        break;
    case Opcode::READY:
        take_ready(slot, message);
        break;
    default:
        break;
    }
}

// A chat line goes to the others as it is (its last byte zeroed), and
// RETURNED.
void Host::match_over_message(std::size_t slot, std::span<const std::uint8_t> message) {
    if (message.size() < OPCODE_SIZE) {
        return;
    }

    const Opcode opcode = opcode_of(message).value();
    if (opcode == Opcode::RETURNED) {
        take_returned(message);
        return;
    }

    if (opcode != Opcode::CHAT || message.size() < CHAT_SIZE) {
        return;
    }

    std::vector<std::uint8_t> relayed(message.begin(), message.end());
    relayed.back() = 0;
    send_others(relayed, slot);
    remember(read_chat(relayed).value());
}

// Opcode 37, 8 bytes or more: the row is back. WA.exe sets the flag of any
// row under 13, and of a negative one before the table; such a row is left
// alone here. Every player gets the rows that are back.
void Host::take_returned(std::span<const std::uint8_t> message) {
    const auto row = read_word_message(message);
    if (!row) {
        return;
    }

    if (*row >= 0 && *row < static_cast<std::int32_t>(PLAYER_ROWS)) {
        rows_.at(static_cast<std::size_t>(*row))[row::LOADED] = 1;
    }

    if (everyone_back()) {
        calling_back_ = false;
    }

    send_returned_rows();
}

void Host::send_returned_rows() {
    ReturnedRows back{};
    std::ranges::transform(rows_, back.begin(), [](const PlayerRow& player) { return player[row::LOADED]; });
    send_all(returned_rows(back));
}

// The pass of the end screen and of the match-over screen.
void Host::round_pass(const std::array<std::size_t, HOST_SLOTS>& unsent) {
    const bool end_screen = stage_ == HostStage::END_SCREEN;

    for (std::size_t slot = 0; slot < HOST_SLOTS; ++slot) {
        Slot& each = slots_.at(slot);
        if (!each.lost && each.step != SlotStep::CLOSED) {
            // In the end screen: a piece once the connection has sent
            // everything.
            if (end_screen && each.step == SlotStep::LOBBY && unsent.at(slot) == 0 && each.outgoing.empty()) {
                send_map_piece(slot);
            }

            continue;
        }

        if (each.row >= 0) {
            const auto row = static_cast<std::size_t>(each.row);
            rows_.at(row)[row::LOADED] = 1;

            if (!everyone_back()) {
                continue;
            }

            each.row = -1;
            drop_row(row);
            send_all(player_left(static_cast<std::int32_t>(row)));

            if (end_screen) {
                send_returned_rows();
                unready_host();
            }
        }

        each.step = SlotStep::FREE;
        each.lost = false;
        each.outgoing.clear();
    }
}

// Every row back, then the lobby's start check, which also needs every present
// row ready unless the host is alone. So no player is still in the lobby when
// the round starts, where its connection would drop the round's first frames.
bool Host::can_start_next_round() const {
    return stage_ == HostStage::END_SCREEN && next_round_shows() && everyone_back() &&
           readiness() != Readiness::CANNOT_START;
}

// Whether the next round shows: (alliances != 1) + 1 groups needed, and the
// groups counted again at each look.
bool Host::next_round_shows() const {
    if (stage_ != HostStage::END_SCREEN) {
        return false;
    }

    const std::size_t needed = round_alliances_ == 1 ? 1 : 2;
    return alliances() >= needed;
}

std::size_t Host::alliances() const {
    std::array<bool, LAST_COLOUR + 1> in{};
    for (const TeamData& data : teams_) {
        if (team_active(data)) {
            in.at(data[team::COLOUR]) = true;
        }
    }

    return static_cast<std::size_t>(std::ranges::count(in, true));
}

bool Host::start_next_round(std::int32_t seed) {
    if (!can_start_next_round()) {
        return false;
    }

    send_all(start_game({.seed = seed, .logic_version = logic_version_}));
    stage_ = HostStage::PLAYING;
    calling_back_ = false;
    round_alliances_ = alliances();
    return true;
}

// The end screen's and the match-over screen's way back to the lobby.
bool Host::can_go_back_to_lobby() const {
    if (stage_ == HostStage::MATCH_OVER) {
        return everyone_back();
    }

    return stage_ == HostStage::END_SCREEN && everyone_back() && rows_too_old_to_go_back().empty();
}

std::vector<std::size_t> Host::rows_too_old_to_go_back() const {
    std::vector<std::size_t> old;
    for (std::size_t row = 1; row < PLAYER_ROWS; ++row) {
        const PlayerRow& player = rows_.at(row);
        if (row_present(player) &&
            slots_.at(static_cast<std::size_t>(machine_of(player))).version < BACK_TO_LOBBY_VERSION) {
            old.push_back(row);
        }
    }

    return old;
}

std::vector<std::size_t> Host::lost_rows() const { return gone_rows(false); }

std::vector<std::size_t> Host::left_rows() const { return gone_rows(true); }

std::vector<std::size_t> Host::gone_rows(bool quitting) const {
    std::vector<std::size_t> gone;
    for (const Slot& each : slots_) {
        if (each.row >= 0 && (each.lost || each.step == SlotStep::CLOSED) && each.quitting == quitting) {
            gone.push_back(static_cast<std::size_t>(each.row));
        }
    }

    return gone;
}

bool Host::back_to_lobby() {
    if (!can_go_back_to_lobby()) {
        return false;
    }

    send_all(bare(Opcode::BACK_TO_LOBBY));
    reopen_lobby();
    return true;
}

// The host screen opened again: the listener opened again, every team's wins
// cleared, a generated map's name to the players before 134.
void Host::reopen_lobby() {
    stage_ = HostStage::LOBBY;
    calling_back_ = false;

    // The lobby's constructor clears every back byte and puts the host's own
    // row back; opening it again clears every ready flag, the host's own too.
    // No message says so: a WA.exe player's lobby clears its own the same way
    // as BACK_TO_LOBBY takes it there.
    clear_back();
    clear_ready();

    for (TeamData& data : teams_) {
        data[team::WINS] = 0;
    }

    if (!options_.map.named) {
        return;
    }

    for (std::size_t slot = 0; slot < HOST_SLOTS; ++slot) {
        if (in_lobby(slot) && slots_.at(slot).version < MAP_AGAIN_VERSION) {
            send(slot, map_descriptor(*options_.map.named));
        }
    }
}

void Host::end_game() {
    if (stage_ == HostStage::END_SCREEN || stage_ == HostStage::MATCH_OVER) {
        close_all();
    }
}

// Every connection closed and its row forgotten, the listener too.
void Host::close_all() {
    for (Slot& each : slots_) {
        if (each.step != SlotStep::FREE) {
            each.step = SlotStep::CLOSED;
        }

        each.row = -1;
        each.outgoing.clear();
    }

    stage_ = HostStage::ENDED;
    calling_back_ = false;
}

// The chat box of the host screen, of the end screen and of the match-over
// screen (the host builds it, and sends what is typed).
bool Host::chat_open() const {
    return stage_ == HostStage::LOBBY || stage_ == HostStage::END_SCREEN || stage_ == HostStage::MATCH_OVER;
}

}  // namespace wh::protocol::lobby

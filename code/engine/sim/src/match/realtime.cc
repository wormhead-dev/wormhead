// SPDX-License-Identifier: GPL-3.0-or-later
#include <match/realtime.hh>

#include <manager/turn.hh>
#include <match/draws.hh>
#include <match/registry.hh>
#include <match/send.hh>
#include <world/collision.hh>
#include <world/entities.hh>
#include <world/entity_sound.hh>
#include <worms/worm.hh>
#include <worms/worm_pickup.hh>
#include <worms/worm_sound.hh>
#include <worms/worm_teleport.hh>
#include <worms/worm_weapons.hh>

#include <wh/math/random.hh>
#include <wh/sim/checksum/sync_hash.hh>
#include <wh/sim/frame_rate.hh>
#include <wh/sim/messages/signal.hh>
#include <wh/sim/messages/team_message.hh>
#include <wh/sim/state/layer.hh>
#include <wh/sim/state/realtime.hh>
#include <wh/sim/state/rules.hh>
#include <wh/sim/state/weapon_def.hh>
#include <wh/sim/state/worm_state.hh>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <tuple>
#include <type_traits>
#include <variant>
#include <vector>

namespace wh::sim {

namespace {

std::uint32_t team_count(const MatchState& match) {
    return std::min<std::uint32_t>(match.data.teams.team_count, REALTIME_TEAM_SLOTS);
}

std::uint8_t team_bit(std::uint32_t team) { return static_cast<std::uint8_t>(1U << (team - 1)); }

// The players realtime_players has a bit for.
constexpr std::uint32_t PLAYER_BITS = 32;

// Spreads the teams' seeds over the generator's states: the golden ratio's
// 32-bit fraction, so no two teams start their streams close together.
constexpr std::uint32_t TEAM_SEED_SPREAD = 0x9E3779B9;

// The checksum's bytes: the mode, the started teams, their worm choice, the team first in the
// hidden move's ties and the turn's phase, then words: whether there is a
// finish, its four sides, the winner, the phase's frames, and each team's
// generator, finishing frame, mark (whether it has one, the worm, its place
// and its frame), press's frame, count of held keys, and retreat's stage and
// time.
constexpr std::size_t MARK_WORDS = 5;
constexpr std::size_t CHECKSUM_WORDS = 7 + ((6 + MARK_WORDS) * REALTIME_TEAM_SLOTS);
constexpr std::size_t CHECKSUM_BYTES = 5 + (4 * CHECKSUM_WORDS);
// Each crate claim after them: the crate, the team and the frame; then each
// team's held keys: the key and its frame.
constexpr std::size_t CLAIM_BYTES = std::size_t{4} * 3;
constexpr std::size_t HELD_KEY_BYTES = std::size_t{4} * 2;

// A key command's bytes: the team (team_message.h).
constexpr std::int32_t KEY_BYTES = 4;

// A team the turn's scheduler could give a turn: not out, with
// worms and health, and not passive.
bool in_play(const MatchState& match, std::uint32_t team) {
    const TeamRecord& record = match.data.teams.teams[team - 1];
    if (record.eliminated != 0 || record.worm_count <= 0 ||
        match.settings.roster[static_cast<std::size_t>(team - 1)].passive != 0) {
        return false;
    }

    const auto count =
        static_cast<std::size_t>(std::clamp(record.worm_count, 0, static_cast<std::int32_t>(record.worms.size())));
    std::uint32_t health = 0;

    for (std::size_t worm = 0; worm < count; ++worm) {
        health += static_cast<std::uint32_t>(record.worms[worm].health);
    }

    return static_cast<std::int32_t>(health) > 0;
}

// A worm still in the match: one with health that is neither drowning nor
// dead. Only such a worm finishes a race or takes a hidden move's crate.
bool standing(const MatchState& match, const Worm& worm) {
    const std::uint32_t team = worm.block.team;
    const std::uint32_t slot = worm.block.slot;
    if (team < 1 || team > REALTIME_TEAM_SLOTS || slot < 1 || slot > match.data.teams.teams[team - 1].worms.size()) {
        return false;
    }

    const WormRecord& record = match.data.teams.teams[team - 1].worms[slot - 1];
    return record.health > 0 && record.control_state != WormState::DROWNING && record.control_state != WormState::DEAD;
}

// The tools a worm may use in a hidden move: they move it, and none reaches
// another team's worm or the land. The low gravity and the fast walk are
// not among them: they change the whole frame's gravity and pace for the
// holder's team (run_turn).
bool moving_tool(ids::Weapon weapon) {
    switch (weapon) {
    case ids::Weapon::NINJA_ROPE:
    case ids::Weapon::BUNGEE:
    case ids::Weapon::PARACHUTE:
    case ids::Weapon::TELEPORT:
    case ids::Weapon::JET_PACK:
        return true;
    default:
        return false;
    }
}

// The weapons the move and shoot leaves out: the sheep steered after their
// launch, and the low gravity and the fast walk, as moving_tool says.
constexpr std::array LEFT_OUT{
    ids::Weapon::SUPER_SHEEP,
    ids::Weapon::AQUA_SHEEP,
    ids::Weapon::LOWGRAVITY,
    ids::Weapon::FASTWALK,
};

// The keys a team's player gives its worm: wh-input's keys, and its
// cursor's, weapon's and worm select's commands.
constexpr std::array PLAYER_KEYS{
    MessageId::AIM_POSITION,
    MessageId::SET_TARGET_HANDLE,
    MessageId::SET_CURSOR_WAY,
    MessageId::ARM_POSITION_LOCK,
    MessageId::CAPTURE_POSITION_LOCK,
    MessageId::WALK_LEFT,
    MessageId::WALK_RIGHT,
    MessageId::AIM_UP,
    MessageId::AIM_DOWN,
    MessageId::FACE_LEFT,
    MessageId::FACE_RIGHT,
    MessageId::JUMP,
    MessageId::BACKFLIP,
    MessageId::FIRE,
    MessageId::FIRE_RELEASED,
    MessageId::SWIM,
    MessageId::LEAVE_WATER,
    MessageId::DETONATE,
    MessageId::STEER_LEFT,
    MessageId::STEER_RIGHT,
    MessageId::SET_FUSE,
    MessageId::SET_COUNT,
    MessageId::SET_BOUNCE,
    MessageId::SET_TARGET,
    MessageId::SELECT_WEAPON,
    MessageId::NEXT_WORM,
    MessageId::LOCK_FACING,
};

// The keys of a player's the aim lets its team's worm have until the team
// holds its press: those that aim, turn, and choose and set the weapon.
constexpr std::array AIM_KEYS{
    MessageId::AIM_POSITION,
    MessageId::SET_TARGET_HANDLE,
    MessageId::SET_CURSOR_WAY,
    MessageId::ARM_POSITION_LOCK,
    MessageId::CAPTURE_POSITION_LOCK,
    MessageId::AIM_UP,
    MessageId::AIM_DOWN,
    MessageId::FACE_LEFT,
    MessageId::FACE_RIGHT,
    MessageId::SET_FUSE,
    MessageId::SET_COUNT,
    MessageId::SET_BOUNCE,
    MessageId::SET_TARGET,
    MessageId::SELECT_WEAPON,
    MessageId::LOCK_FACING,
};

// The worm through which team `team` takes its keys, as it routes them
// (send_turn_worm): none for a team without its turn, or once its worm is
// done.
ObjectId keyed_worm(const MatchState& match, std::int32_t team) {
    const auto* const team_node = match.objects.find(find_team(match.objects, team));
    const auto* const object = team_node != nullptr ? std::get_if<Team>(&team_node->kind) : nullptr;
    if (object == nullptr || object->block.has_turn == 0 || object->block.worm_done != 0) {
        return NO_OBJECT;
    }

    return find_worm(match.objects, team, object->block.worm);
}

// The worm `id` names, an id from the registry (find_worm), which names no
// removed object.
const Worm* worm_at(const MatchState& match, ObjectId id) {
    const auto* const node = match.objects.find(id);
    return node == nullptr ? nullptr : std::get_if<Worm>(&node->kind);
}

// Team `team`'s worm in play, by its slot (none for slot 0).
ObjectId worm_in_play(const MatchState& match, std::uint32_t team) {
    return find_worm(match.objects, static_cast<std::int32_t>(team),
                     static_cast<std::int32_t>(match.data.teams.teams[team - 1].active_worm));
}

// A team's place in the hidden move's order of ties: 0 for the team drawn
// first, then on through the teams, round from the sixth to the first.
std::uint32_t tie_rank(const RealtimeState& state, std::uint32_t team) {
    return static_cast<std::uint32_t>((team + REALTIME_TEAM_SLOTS - state.tie_first) % REALTIME_TEAM_SLOTS);
}

// A claim on a crate, and the worm in play of the team that made it.
struct Taker {
    CrateClaim claim;
    ObjectId worm = NO_OBJECT;
};

// The claim on `crate` that takes it: the first made by a team whose worm in
// play is still in the match, of the claims of its frame the first in the
// order of ties; none when there is no such claim.
std::optional<Taker> first_claim(const MatchState& match, const RealtimeState& state, ObjectId crate) {
    std::optional<Taker> first;

    // The claims are in the order they were made, so in their frames' order.
    for (const CrateClaim& claim : state.claims) {
        const ObjectId id = worm_in_play(match, claim.team);
        const Worm* const worm = worm_at(match, id);
        if (claim.crate != crate || worm == nullptr || !standing(match, *worm)) {
            continue;
        }

        if (!first ||
            (claim.frame == first->claim.frame && tie_rank(state, claim.team) < tie_rank(state, first->claim.team))) {
            first = Taker{.claim = claim, .worm = id};
        }
    }

    return first;
}

// The worm whose weapon `command`, a fire key or a jump key, would use, when
// that weapon is not one of the moving tools: a fire key in a state that
// fires (fire_uses_weapon), or the jump key of a flung worm under the
// super-weapon rope rolls (jump_while_flung). None for any other.
const Worm* attacker(const MatchState& match, const Command& command) {
    if ((command.id != MessageId::FIRE && command.id != MessageId::JUMP) || command.payload.empty()) {
        return nullptr;
    }

    const auto* const node = match.objects.find(keyed_worm(match, command.payload.front()));
    const auto* const worm = node != nullptr ? std::get_if<Worm>(&node->kind) : nullptr;
    if (worm == nullptr || weapon_in_hand(*worm, match) == nullptr || worm->block.active == 0 ||
        moving_tool(weapon_kind(worm->block.weapon))) {
        return nullptr;
    }

    const WormState state = state_of(*worm);
    const bool attacks = command.id == MessageId::FIRE
                             ? fire_uses_weapon(state)
                             : state == WormState::KNOCKED && match.settings.super_weapons != SuperWeapons::OFF;
    return attacks ? worm : nullptr;
}

// Whether `command` would use the weapon in its team's worm's hand, one that
// is not a moving tool (attacker).
bool uses_attack(const MatchState& match, const Command& command) { return attacker(match, command) != nullptr; }

// Whether team `team`'s worm in play is still busy with its turn's move (its
// record's turn_running); not for a team with none.
bool worm_turn_running(const MatchState& match, std::uint32_t team) {
    const TeamRecord& record = match.data.teams.teams[team - 1];
    const std::uint32_t index = record.active_worm - 1;
    return index < record.worms.size() && record.worms[index].turn_running != 0;
}

// The aim's take on a player's key (refused_in_hidden_move): whether the
// manager does not hear it.
bool refused_in_aim(MatchStage& stage, MatchState& match, const Command& command) {
    if (!std::ranges::contains(PLAYER_KEYS, command.id)) {
        return false;
    }

    const std::int32_t word = command.payload.empty() ? 0 : command.payload.front();
    if (word < 1 || word > static_cast<std::int32_t>(REALTIME_TEAM_SLOTS)) {
        return true;
    }

    RealtimeState& state = match.realtime.value();
    const auto slot = static_cast<std::size_t>(word - 1);
    std::vector<HeldKey>& held = state.held[slot];
    const std::uint32_t frame = match.data.frame.frame;

    // The release of the held press is held too, once.
    if (command.id == MessageId::FIRE_RELEASED) {
        if (held.size() == 1) {
            held.push_back(HeldKey{.id = MessageId::FIRE_RELEASED, .at = frame - state.held_from[slot]});
        }

        return true;
    }

    if (!held.empty()) {
        return true;
    }

    if (command.id == MessageId::FIRE) {
        if (uses_attack(match, command)) {
            held.push_back(HeldKey{.id = MessageId::FIRE, .at = 0});
            state.held_from[slot] = frame;
        }

        return true;
    }

    // A walk key turns the worm, as the face keys do, and moves it not.
    const ObjectId worm = keyed_worm(match, word);
    if ((command.id == MessageId::WALK_LEFT || command.id == MessageId::WALK_RIGHT) && worm != NO_OBJECT) {
        const MessageId face = command.id == MessageId::WALK_LEFT ? MessageId::FACE_LEFT : MessageId::FACE_RIGHT;
        stage.deliver(
            worm,
            Message{.id = face, .sender = match.objects.root(), .payload = command.payload, .size = command.size});
    }

    return !std::ranges::contains(AIM_KEYS, command.id);
}

// The keys team `team` holds that are due on the fire's frame `frame`, given
// to the manager as its player's keys.
void give_held_keys(MatchDelivery& delivery, std::uint32_t team, std::uint32_t frame) {
    const auto number = static_cast<std::int32_t>(team);
    std::vector<MessageId> due;

    for (const HeldKey& key : delivery.context().realtime.value().held[team - 1]) {
        if (key.at == frame) {
            due.push_back(key.id);
        }
    }

    for (const MessageId id : due) {
        if (id == MessageId::FIRE) {
            send_manager(delivery, FireKey{.team = number}, KEY_BYTES);
        } else {
            send_manager(delivery, FireReleased{.team = number}, KEY_BYTES);
        }
    }
}

// Whether a shot of any team's is under way: a team counts its weapon's
// effects still running (TeamBlock::busy).
bool shot_under_way(const MatchState& match) {
    for (std::uint32_t team = 1; team <= team_count(match); ++team) {
        const auto* const node = match.objects.find(find_team(match.objects, static_cast<std::int32_t>(team)));
        const auto* const object = node != nullptr ? std::get_if<Team>(&node->kind) : nullptr;
        if (object != nullptr && object->block.busy != 0) {
            return true;
        }
    }

    return false;
}

// Whether the fire is over, its frames counted (run_hidden_phase).
bool fire_over(const MatchState& match, const RealtimeState& state) {
    if (state.phase_frames >= FIRE_MOST_FRAMES) {
        return true;
    }

    std::uint32_t last = 0;

    for (const std::vector<HeldKey>& keys : state.held) {
        for (const HeldKey& key : keys) {
            last = std::max(last, key.at);
        }
    }

    return state.phase_frames > last + FIRE_SETTLE_FRAMES && match.data.frame.physics_countdown == 0 &&
           !shot_under_way(match);
}

// Whether worm `self`'s shape at pixel (x, y) overlaps another worm.
bool overlaps_worm(const MatchState& match, ObjectId self, std::int32_t x, std::int32_t y) {
    const std::uint32_t shape = entity_of(match, self)->block.shape;
    return std::ranges::any_of(match.world.entities.slots(), [&](ObjectId id) {
        const EntityBase* const other = entity_of(match, id);
        return other != nullptr && id != self && worm_layer(other->block.layer) &&
               shapes_overlap(match, shape, x, y, other->block.shape, other->block.x.whole(), other->block.y.whole());
    });
}

// Worm `self`, when it overlaps another worm, moves to the nearest point
// within 16 pixels (search_points) where it overlaps no worm and nothing in
// its way stops it (move_to); it stays where it is when there is none.
void move_apart(MatchState& match, ObjectId self) {
    const EntityBlock& entity = entity_of(match, self)->block;
    const std::int32_t x = entity.x.whole();
    const std::int32_t y = entity.y.whole();
    if (!overlaps_worm(match, self, x, y)) {
        return;
    }

    for (const SearchPoint point : search_points()) {
        const std::int32_t to_x = x + point.dx;
        const std::int32_t to_y = y + point.dy;
        if (!overlaps_worm(match, self, to_x, to_y) &&
            move_to(match, self, math::Fixed::from_int(to_x), math::Fixed::from_int(to_y))) {
            return;
        }
    }
}

// A turn's phases start over: the move, no key held, and no retreat.
void clear_phases(RealtimeState& state) {
    state.phase = HiddenPhase::MOVE;
    state.phase_frames = 0;
    state.held = {};
    state.held_from = {};
    state.retreats = {};
}

}  // namespace

bool realtime_active(const MatchState& match) {
    return match.realtime.has_value() && match.settings.rules().wormhead();
}

bool realtime_race(const MatchState& match) {
    return realtime_active(match) && match.realtime.value().rule.mode == RealtimeMode::RACE;
}

bool realtime_hidden(const MatchState& match) {
    if (!realtime_active(match)) {
        return false;
    }

    return match.realtime.value().rule.mode != RealtimeMode::RACE;
}

bool hidden_shots(const MatchState& match) {
    return realtime_active(match) && match.realtime.value().rule.mode == RealtimeMode::MOVE_AND_SHOOT;
}

bool race_turn(const MatchState& match) {
    if (!realtime_race(match)) {
        return false;
    }

    const ManagerTurnBlock& turn = match.objects.get<Manager>(match.objects.root()).turn;
    return turn.team != 0 && turn.cursors.placing_worms == 0;
}

bool hidden_turn(const MatchState& match) {
    if (!realtime_hidden(match)) {
        return false;
    }

    const ManagerTurnBlock& turn = match.objects.get<Manager>(match.objects.root()).turn;
    return turn.team != 0 && turn.cursors.placing_worms == 0;
}

bool move_phase(const MatchState& match) {
    return hidden_turn(match) && match.realtime.value().phase == HiddenPhase::MOVE;
}

bool hidden_move(const MatchState& match) {
    if (!hidden_turn(match)) {
        return false;
    }

    const HiddenPhase phase = match.realtime.value().phase;
    return phase == HiddenPhase::MOVE || phase == HiddenPhase::AIM;
}

bool realtime_keeps_turn(const MatchState& match) { return race_turn(match) || hidden_turn(match); }

bool hidden_move_refuses(const MatchState& match, const Command& command) {
    if (!move_phase(match) || match.transient.sync.replaying != 0) {
        return false;
    }

    if (!hidden_shots(match)) {
        return uses_attack(match, command);
    }

    const Worm* const worm = attacker(match, command);
    return worm != nullptr && std::ranges::contains(LEFT_OUT, weapon_kind(worm->block.weapon));
}

void start_hidden_retreat(MatchState& match, const WeaponPutAway& put_away) {
    const auto slot = static_cast<std::uint32_t>(put_away.team) - 1U;
    const auto weapon = static_cast<std::uint32_t>(put_away.weapon);
    if (!hidden_shots(match) || !move_phase(match) || slot >= REALTIME_TEAM_SLOTS || weapon >= WEAPON_COUNT) {
        return;
    }

    const Settings& settings = match.settings;
    HiddenRetreat& retreat = match.realtime.value().retreats[slot];
    if (match.setup.weapons[weapon].starts_retreat == 0 || settings.shots_keep_turn ||
        retreat.stage != RetreatStage::NONE) {
        return;
    }

    // The worm's state as it puts the weapon away, read as set_weapon_retreat
    // reads the holder's; a team with no worm in play has none.
    const TeamRecord& record = match.data.teams.teams[slot];
    const std::uint32_t index = record.active_worm - 1;
    const std::optional<WormState> state =
        index < record.worms.size() ? std::optional{record.worms[index].control_state} : std::nullopt;
    retreat.stage = RetreatStage::PENDING;
    retreat.ms = weapon_retreat_ms(match, put_away.weapon, 1000U * settings.retreat_seconds, state);
}

void run_hidden_retreats(MatchDelivery& delivery) {
    MatchState& match = delivery.context();
    if (!move_phase(match)) {
        return;
    }

    for (std::uint32_t team = 1; team <= REALTIME_TEAM_SLOTS; ++team) {
        HiddenRetreat& retreat = match.realtime.value().retreats[team - 1];
        const auto number = static_cast<std::int32_t>(team);

        // Once its worm is done with the shot the retreat starts and the
        // team's weapon choice closes, as run_turn's does; but no message 60,
        // which every team's worm would hear, its charge put on hold.
        if (retreat.stage == RetreatStage::PENDING && !worm_turn_running(match, team)) {
            const auto total = static_cast<std::int32_t>(retreat.ms);
            retreat.stage = RetreatStage::RUNNING;
            retreat.ms = static_cast<std::uint32_t>(total <= 0 ? 1 : total);
            send_registered(delivery, number, RegistryKind::TEAM, CloseWeaponChoice{});
        } else if (retreat.stage == RetreatStage::RUNNING) {
            retreat.ms -= FRAME_MS;

            if (static_cast<std::int32_t>(retreat.ms) <= 0) {
                retreat.stage = RetreatStage::OVER;
                retreat.ms = 0;
                send_manager(delivery, WormDone{.team = number});
            }
        }
    }
}

bool hidden_retreat_begun(const MatchState& match, std::int32_t team) {
    const auto slot = static_cast<std::uint32_t>(team) - 1U;
    return realtime_active(match) && slot < REALTIME_TEAM_SLOTS &&
           match.realtime.value().retreats[slot].stage != RetreatStage::NONE;
}

bool refused_in_hidden_move(MatchStage& stage, MatchState& match, const Command& command) {
    if (!hidden_turn(match) || match.transient.sync.replaying != 0) {
        return false;
    }

    const HiddenPhase phase = match.realtime.value().phase;
    if (phase == HiddenPhase::AIM) {
        return refused_in_aim(stage, match, command);
    }

    if (phase != HiddenPhase::MOVE) {
        return std::ranges::contains(PLAYER_KEYS, command.id);
    }

    if (!hidden_move_refuses(match, command)) {
        return false;
    }

    stage.call(keyed_worm(match, command.payload.front()), [](auto& object, MatchDelivery& delivery) {
        if constexpr (std::is_same_v<std::remove_cvref_t<decltype(object)>, Worm>) {
            warning_beep(delivery, heard_from(delivery.self(), object.entity.block));
        }
    });
    return true;
}

void claim_crate(MatchState& match, ObjectId crate, std::uint32_t team) {
    std::vector<CrateClaim>& claims = match.realtime.value().claims;
    if (std::ranges::any_of(claims,
                            [&](const CrateClaim& claim) { return claim.crate == crate && claim.team == team; })) {
        return;
    }

    claims.push_back(CrateClaim{.crate = crate, .team = team, .frame = match.data.frame.frame});
}

void enable_realtime(MatchState& match, const RealtimeRule& rule) {
    match.settings.logic_version = WORMHEAD_LOGIC_VERSION;
    RealtimeState& state = match.realtime.emplace();
    state.rule = rule;

    for (std::uint32_t team = 1; team <= REALTIME_TEAM_SLOTS; ++team) {
        math::Lcg seed(match.data.random.match_random ^ (TEAM_SEED_SPREAD * team));
        state.team_random[team - 1] = seed.next();
    }
}

std::uint32_t draw_team_random(MatchState& match, std::uint32_t team) {
    if (!realtime_active(match) || team < 1 || team > REALTIME_TEAM_SLOTS) {
        return draw_match_random(match);
    }

    std::uint32_t& state = match.realtime.value().team_random[team - 1];
    math::MatchRandom random(state);
    const std::uint32_t value = random.next(match.data.frame.frame);
    state = random.state();
    return value;
}

bool realtime_plays(const MatchState& match, std::uint32_t team) {
    if (team == 0) {
        return false;
    }

    if (team == match.data.frame.turn_team) {
        return true;
    }

    return realtime_active(match) && team <= REALTIME_TEAM_SLOTS &&
           (match.realtime.value().playing & team_bit(team)) != 0;
}

bool realtime_turn(const MatchState& match) { return realtime_active(match) && match.realtime.value().playing != 0; }

bool may_choose_worm(const MatchState& match, std::uint32_t team) {
    if (!realtime_turn(match) || team == match.data.frame.turn_team) {
        return match.data.frame.worm_select != 0;
    }

    return team > 0 && team <= REALTIME_TEAM_SLOTS && (match.realtime.value().choosing_worm & team_bit(team)) != 0;
}

void set_worm_choice(MatchState& match, std::uint32_t team, bool allowed) {
    if (!realtime_turn(match) || team == match.data.frame.turn_team) {
        match.data.frame.worm_select = allowed ? 1 : 0;
    } else if (realtime_plays(match, team)) {
        const std::uint8_t bit = team_bit(team);
        std::uint8_t& choosing = match.realtime.value().choosing_worm;
        choosing = static_cast<std::uint8_t>(allowed ? choosing | bit : choosing & ~bit);
    }
}

std::uint32_t realtime_players(const MatchState& match) {
    if (!realtime_turn(match)) {
        return 0;
    }

    std::uint32_t players = 0;

    for (std::uint32_t team = 1; team <= team_count(match); ++team) {
        const auto player = static_cast<std::uint32_t>(match.data.teams.teams[team - 1].player);
        if (realtime_plays(match, team) && player < PLAYER_BITS) {
            players |= 1U << player;
        }
    }

    return players;
}

void start_realtime_turns(Manager& manager, MatchDelivery& delivery) {
    MatchState& match = delivery.context();
    if (!realtime_active(match)) {
        return;
    }

    RealtimeState& state = match.realtime.value();
    state.playing = 0;
    state.choosing_worm = 0;
    state.claims.clear();
    state.tie_first = 0;
    state.marks = {};
    clear_phases(state);
    const ManagerTurnBlock& turn = manager.turn;
    if (turn.team == 0 || turn.cursors.placing_worms != 0 || match.data.random.game_state == GameState::FAULT) {
        return;
    }

    // The hidden move's order of ties, drawn as it starts.
    if (realtime_hidden(match)) {
        state.tie_first = static_cast<std::uint8_t>(1 + (draw_match_random(match) % team_count(match)));
    }

    for (std::uint32_t team = 1; team <= team_count(match); ++team) {
        if (team == turn.team || !in_play(match, team)) {
            continue;
        }

        const auto number = static_cast<std::int32_t>(team);
        state.playing = static_cast<std::uint8_t>(state.playing | team_bit(team));
        set_worm_choice(match, team, starts_with_worm_choice(match, team));
        send_registered(delivery, number, RegistryKind::TEAM, NextWorm{.team = number});
        send_manager(delivery, TurnStarts{.team = number});

        // A team without its worm's object stops the match, as the holder's
        // does.
        if (match.data.random.game_state == GameState::FAULT) {
            state.playing = static_cast<std::uint8_t>(state.playing & ~team_bit(team));
            state.choosing_worm = static_cast<std::uint8_t>(state.choosing_worm & ~team_bit(team));
            return;
        }

        send_manager(delivery, TurnStarted{.team = number});
    }
}

void end_realtime_turns(MatchDelivery& delivery) {
    MatchState& match = delivery.context();
    if (!realtime_active(match)) {
        return;
    }

    const std::uint8_t playing = match.realtime.value().playing;
    match.realtime.value().playing = 0;
    match.realtime.value().choosing_worm = 0;
    clear_phases(match.realtime.value());

    for (std::uint32_t team = 1; team <= REALTIME_TEAM_SLOTS; ++team) {
        if ((playing & team_bit(team)) == 0) {
            continue;
        }

        const auto number = static_cast<std::int32_t>(team);
        send_manager(delivery, TurnEnds{.team = number});
        send_manager(delivery, WormTurnOver{.team = number});
        send_manager(delivery, RetreatEnds{.team = number});
    }
}

void track_hidden_moves(MatchState& match) {
    if (!move_phase(match)) {
        return;
    }

    RealtimeState& state = match.realtime.value();

    for (std::uint32_t team = 1; team <= team_count(match); ++team) {
        const std::uint32_t slot = match.data.teams.teams[team - 1].active_worm;
        const Worm* const worm = worm_at(match, worm_in_play(match, team));
        if (!realtime_plays(match, team) || worm == nullptr) {
            continue;
        }

        std::optional<MoveMark>& mark = state.marks[team - 1];
        const MoveMark kept = mark.value_or(MoveMark{});
        const MoveMark here{
            .worm = slot, .x = worm->entity.block.x.whole(), .y = worm->entity.block.y.whole(), .frame = kept.frame};
        if (!mark || here != kept) {
            mark = MoveMark{.worm = here.worm, .x = here.x, .y = here.y, .frame = match.data.frame.frame};
        }
    }
}

void give_claimed_crates(MatchDelivery& delivery) {
    MatchState& match = delivery.context();
    if (!move_phase(match)) {
        return;
    }

    std::vector<ObjectId> crates;

    for (const CrateClaim& claim : match.realtime.value().claims) {
        if (!std::ranges::contains(crates, claim.crate)) {
            crates.push_back(claim.crate);
        }
    }

    for (const ObjectId crate : crates) {
        const std::optional<Taker> first = first_claim(match, match.realtime.value(), crate);
        if (!first) {
            continue;
        }

        delivery.call(first->worm, [&](auto& object, MatchDelivery& own) {
            if constexpr (std::is_same_v<std::remove_cvref_t<decltype(object)>, Worm>) {
                static_cast<void>(take_claimed_crate(object, own, crate));
            }
        });
    }

    match.realtime.value().claims.clear();
}

bool next_hidden_phase(MatchDelivery& delivery) {
    MatchState& match = delivery.context();
    RealtimeState& state = match.realtime.value();
    if (state.rule.mode != RealtimeMode::MOVE_AIM_FIRE) {
        return false;
    }

    if (state.phase == HiddenPhase::MOVE) {
        give_claimed_crates(delivery);
        state.phase = HiddenPhase::LOOK;
        move_worms_apart(match);
        return true;
    }

    state.phase = HiddenPhase::FIRE;
    state.phase_frames = 0;
    return true;
}

bool run_hidden_phase(ManagerTurnBlock& turn, MatchDelivery& delivery) {
    MatchState& match = delivery.context();
    if (!hidden_turn(match)) {
        return false;
    }

    RealtimeState& state = match.realtime.value();
    if (state.phase == HiddenPhase::LOOK) {
        if (++state.phase_frames >= LOOK_FRAMES) {
            const std::int32_t turn_ms = 1000 * match.settings.turn_seconds;
            state.phase = HiddenPhase::AIM;
            state.phase_frames = 0;
            turn.turn_time_left_ms = turn_ms;
            turn.smoothed_turn_time_ms = static_cast<std::uint32_t>(turn_ms);
            turn.timer_warning_played = 0;
        }

        return false;
    }

    if (state.phase != HiddenPhase::FIRE) {
        return false;
    }

    for (std::uint32_t team = 1; team <= REALTIME_TEAM_SLOTS; ++team) {
        give_held_keys(delivery, team, state.phase_frames);
    }

    ++state.phase_frames;
    return fire_over(match, state);
}

void move_worms_apart(MatchState& match) {
    if (!realtime_hidden(match)) {
        return;
    }

    struct Mover {
        ObjectId worm = NO_OBJECT;
        std::uint32_t frame = 0;
        std::uint32_t rank = 0;
    };

    RealtimeState& state = match.realtime.value();
    std::vector<Mover> movers;

    for (std::uint32_t team = 1; team <= REALTIME_TEAM_SLOTS; ++team) {
        const MoveMark mark = state.marks[team - 1].value_or(MoveMark{});
        const ObjectId id =
            find_worm(match.objects, static_cast<std::int32_t>(team), static_cast<std::int32_t>(mark.worm));
        const Worm* const worm = worm_at(match, id);
        if (worm != nullptr && standing(match, *worm)) {
            movers.push_back(Mover{.worm = id, .frame = mark.frame, .rank = tie_rank(state, team)});
        }
    }

    // The latest to arrive moves first, so each moves off only worms that
    // were there before it.
    std::ranges::sort(
        movers, [](const Mover& a, const Mover& b) { return std::tie(a.frame, a.rank) > std::tie(b.frame, b.rank); });

    for (const Mover& mover : movers) {
        move_apart(match, mover.worm);
    }

    state.marks = {};
    state.tie_first = 0;
}

void finish_race(MatchState& match) {
    if (!race_turn(match) || !match.realtime.value().rule.finish) {
        return;
    }

    RealtimeState& state = match.realtime.value();
    const FinishZone& zone = state.rule.finish.value();
    const std::uint32_t step = match.data.frame.frame + 1;

    for (const ObjectId id : match.world.entities.slots()) {
        const auto* const node = match.objects.find(id);
        const auto* const worm = node == nullptr || node->removed ? nullptr : std::get_if<Worm>(&node->kind);
        if (worm == nullptr || !standing(match, *worm)) {
            continue;
        }

        const std::uint32_t team = worm->block.team;
        const EntityBlock& entity = worm->entity.block;
        if (state.finished[team - 1] == 0 && contains(zone, entity.x.whole(), entity.y.whole())) {
            state.finished[team - 1] = step;
        }
    }

    if (state.winner != 0) {
        return;
    }

    // The first team to finish this frame, in team order.
    for (std::uint32_t team = 1; team <= team_count(match); ++team) {
        if (state.finished[team - 1] == step) {
            state.winner = team;
            break;
        }
    }

    if (state.winner == 0) {
        return;
    }

    for (std::uint32_t team = 1; team <= team_count(match); ++team) {
        if (team != state.winner) {
            match.data.teams.teams[team - 1].eliminated = 1;
        }
    }
}

std::uint32_t realtime_checksum(const MatchState& match) {
    if (!realtime_active(match)) {
        return 0;
    }

    const RealtimeState& state = match.realtime.value();
    std::size_t held_keys = 0;

    for (const std::vector<HeldKey>& keys : state.held) {
        held_keys += keys.size();
    }

    std::vector<std::uint8_t> bytes{static_cast<std::uint8_t>(state.rule.mode), state.playing, state.choosing_worm,
                                    state.tie_first, static_cast<std::uint8_t>(state.phase)};
    bytes.reserve(CHECKSUM_BYTES + (CLAIM_BYTES * state.claims.size()) + (HELD_KEY_BYTES * held_keys));
    const auto put = [&](std::uint32_t word) {
        for (std::size_t byte = 0; byte < 4; ++byte) {
            bytes.push_back(static_cast<std::uint8_t>(word >> (8 * byte)));
        }
    };
    const FinishZone zone = state.rule.finish.value_or(FinishZone{});
    put(state.rule.finish ? 1 : 0);
    put(static_cast<std::uint32_t>(zone.left));
    put(static_cast<std::uint32_t>(zone.top));
    put(static_cast<std::uint32_t>(zone.right));
    put(static_cast<std::uint32_t>(zone.bottom));
    put(state.winner);
    put(state.phase_frames);

    for (std::size_t team = 0; team < REALTIME_TEAM_SLOTS; ++team) {
        put(state.team_random[team]);
        put(state.finished[team]);
        const MoveMark mark = state.marks[team].value_or(MoveMark{});
        put(state.marks[team] ? 1 : 0);
        put(mark.worm);
        put(static_cast<std::uint32_t>(mark.x));
        put(static_cast<std::uint32_t>(mark.y));
        put(mark.frame);
        put(state.held_from[team]);
        put(static_cast<std::uint32_t>(state.held[team].size()));
        put(static_cast<std::uint32_t>(state.retreats[team].stage));
        put(state.retreats[team].ms);
    }

    for (const CrateClaim& claim : state.claims) {
        put(claim.crate.value);
        put(claim.team);
        put(claim.frame);
    }

    for (const std::vector<HeldKey>& keys : state.held) {
        for (const HeldKey& key : keys) {
            put(static_cast<std::uint32_t>(key.id));
            put(key.at);
        }
    }

    return hash_bytes(bytes);
}

}  // namespace wh::sim

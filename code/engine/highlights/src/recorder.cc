// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/highlights/recorder.hh>

#include <wh/math/fixed.hh>
#include <wh/sim/events/match_event.hh>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <type_traits>
#include <utility>
#include <variant>

namespace wh::highlights {

namespace {

constexpr double FIXED_ONE = 65536.0;
// Faster than this (pixels a step), a thing counts as moving; a worm as
// moving on its own.
constexpr double MOVING_SPEED = 0.05;
constexpr double WORM_MOVING_SPEED = 1.0;
// A worm that moves farther than this in a step was teleported or placed:
// that is no travel, and no speed.
constexpr double JUMP_LIMIT = 60.0;
// A bounce: a projectile's direction turns by more than 60 degrees in a
// step (the cosine below a half) while it is fast enough before and after.
constexpr double BOUNCE_SPEED_BEFORE = 0.5;
constexpr double BOUNCE_SPEED_AFTER = 0.3;
constexpr double BOUNCE_COSINE = 0.5;
// A rope run ends this many steps after the worm last hung on a rope, as
// soon as it is back on the ground, or with its turn.
constexpr std::size_t OFF_ROPE_STEPS = 150;

double pixels(math::Fixed value) { return static_cast<double>(value.raw()) / FIXED_ONE; }

double speed_of(const sim::EntityBlock& block) { return std::hypot(pixels(block.speed_x), pixels(block.speed_y)); }

constexpr auto ROPE_STATES = std::to_array({sim::WormState::NINJA_ROPE, sim::WormState::SHOOTING_ROPE});

// Off the ground: flying, falling, on a rope or a bungee.
constexpr auto AIR_STATES = std::to_array({
    sim::WormState::JUMPING,
    sim::WormState::FALLING,
    sim::WormState::FLYING,
    sim::WormState::BUNGEE,
    sim::WormState::PARACHUTE,
    sim::WormState::JET_PACK,
    sim::WormState::NINJA_ROPE,
    sim::WormState::SHOOTING_ROPE,
    sim::WormState::KNOCKED,
    sim::WormState::TUMBLING,
    sim::WormState::TUMBLING_NEW,
});

bool on_rope(sim::WormState state) { return std::ranges::contains(ROPE_STATES, state); }

bool in_air(sim::WormState state) { return std::ranges::contains(AIR_STATES, state); }

// What one of the match's objects is to the recorder: a fire, or a thing in
// the world, and which (a projectile with who launched it, a worm with its
// team and slot).
struct Seen {
    const sim::EntityBlock* block = nullptr;
    bool fire = false;
    bool projectile = false;
    bool worm_object = false;
    std::int32_t team = 0;
    std::int32_t worm = 0;
};

Seen seen_of(const sim::Kind& kind) {
    return std::visit(
        [](const auto& object) {
            using Object = std::remove_cvref_t<decltype(object)>;
            Seen seen;

            if constexpr (std::is_same_v<Object, sim::Fire>) {
                seen.fire = true;
            } else if constexpr (requires { object.entity.block; }) {
                seen.block = &object.entity.block;

                if constexpr (std::is_same_v<Object, sim::Projectile>) {
                    seen.projectile = true;
                    seen.team = object.block.launch.team;
                    seen.worm = object.block.launch.worm;
                } else if constexpr (std::is_same_v<Object, sim::Worm>) {
                    seen.worm_object = true;
                    seen.team = static_cast<std::int32_t>(object.block.team);
                    seen.worm = static_cast<std::int32_t>(object.block.slot);
                }
            }

            return seen;
        },
        kind);
}

}  // namespace

void Recorder::on_event(const sim::MatchEvent& event) noexcept {
    std::visit(
        [this](const auto& value) {
            using Event = std::remove_cvref_t<decltype(value)>;

            if constexpr (std::is_same_v<Event, sim::ExplosionEffects>) {
                ++current().explosions;
            } else if constexpr (std::is_same_v<Event, sim::HealthLost>) {
                const bool counts = value.counts != 0;

                if (counts && !turn_over_) {
                    current().damage += value.amount;
                }

                facts_.hits.push_back({.step = step_,
                                       .team = value.team,
                                       .worm = value.worm,
                                       .amount = value.amount,
                                       .counts = counts,
                                       .after_turn = turn_over_});
            } else if constexpr (std::is_same_v<Event, sim::WeaponUsed>) {
                note_use(value);
            } else if constexpr (std::is_same_v<Event, sim::TurnStarts>) {
                close_runs();
                turn_team_ = value.team;
                turn_first_use_ = facts_.uses.size();
                turn_ended_ = false;
                turn_over_ = false;
                facts_.turns.push_back({.step = step_, .team = value.team});
            } else if constexpr (std::is_same_v<Event, sim::TurnEnds>) {
                // The worm is out of its player's hands: a worm left hanging
                // on its rope ropes no more this turn.
                close_runs();
                turn_ended_ = true;
            } else if constexpr (std::is_same_v<Event, sim::TurnOver>) {
                // The match has counted the turn's damage and forgets its
                // shooter: what is lost from here to the next turn (poison's
                // toll, sudden death's) is nobody's.
                turn_over_ = true;
            }
        },
        event);
}

// A shot of a burst after its first goes on the use the burst began in this
// turn; anything else is a use of its own.
void Recorder::note_use(const sim::WeaponUsed& used) {
    if (used.burst_shots > 1 && facts_.uses.size() > turn_first_use_) {
        WeaponUse& burst = facts_.uses.back();

        if (burst.team == used.team && burst.worm == used.worm && burst.weapon == used.weapon) {
            burst.last = step_;
            return;
        }
    }

    WeaponUse use{.step = step_,
                  .last = step_,
                  .team = used.team,
                  .worm = used.worm,
                  .weapon = used.weapon,
                  .since_rope = {},
                  .since_air = {}};

    if (const auto found = tracks_.find({used.team, used.worm}); found != tracks_.end()) {
        const Track& track = found->second;

        if (track.last_rope) {
            use.since_rope = step_ - *track.last_rope;
        }

        if (track.last_air) {
            use.since_air = step_ - *track.last_air;
        }
    }

    facts_.uses.push_back(use);
}

void Recorder::after_step(const sim::MatchState& state) {
    Second& second = current();
    read_teams(state);

    std::int32_t moving = 0;
    std::int32_t projectiles = 0;
    std::int32_t worms_moving = 0;
    std::int32_t fires = 0;

    for (const auto& node : state.objects) {
        const Seen seen = seen_of(node.kind);

        if (seen.fire) {
            ++fires;
        }

        if (seen.block == nullptr) {
            continue;
        }

        const double speed = speed_of(*seen.block);
        moving += speed > MOVING_SPEED ? 1 : 0;

        if (seen.projectile) {
            ++projectiles;
            follow_projectile(node.id.value, seen.team, seen.worm, *seen.block);
        } else if (seen.worm_object) {
            worms_moving += speed > WORM_MOVING_SPEED ? 1 : 0;
            const WormKey key{seen.team, seen.worm};
            follow_worm(tracks_[key], key, *seen.block);
        }
    }

    land_flights();
    note_deaths(state);

    second.most_moving = std::max(second.most_moving, moving);
    second.most_projectiles = std::max(second.most_projectiles, projectiles);
    second.most_worms_moving = std::max(second.most_worms_moving, worms_moving);
    second.most_fires = std::max(second.most_fires, fires);
    ++step_;
}

Facts Recorder::finish() && {
    close_runs();

    for (const auto& [id, shot] : in_flight_) {
        facts_.flights.push_back(shot.flight);
    }

    std::ranges::stable_sort(facts_.flights, {}, &Flight::first);
    std::ranges::stable_sort(facts_.rope_runs, {}, &RopeRun::start);
    facts_.steps = step_;
    return std::move(facts_);
}

Second& Recorder::current() {
    const std::size_t index = step_ / STEPS_PER_SECOND;

    if (facts_.seconds.size() <= index) {
        facts_.seconds.resize(index + 1);
    }

    return facts_.seconds[index];
}

// The teams and their alliances, once: record k holds team k's alliance in
// its previous_alliance_group (the records are read from 1), the last team's
// in last_team_alliance_group.
void Recorder::read_teams(const sim::MatchState& state) {
    if (teams_read_) {
        return;
    }

    teams_read_ = true;
    const sim::TeamRegion& region = state.data.teams;
    facts_.team_count = static_cast<std::int32_t>(std::min<std::size_t>(region.team_count, MAX_TEAMS));

    for (std::size_t team = 1; team <= MAX_TEAMS; ++team) {
        facts_.alliances.at(team - 1) = team < region.teams.size() ? region.teams.at(team).previous_alliance_group
                                                                   : region.last_team_alliance_group;
    }
}

void Recorder::follow_worm(Track& track, WormKey key, const sim::EntityBlock& block) {
    const auto state = static_cast<sim::WormState>(block.state);
    const double x = pixels(block.x);
    const double y = pixels(block.y);
    const double speed = speed_of(block);
    double moved = track.seen ? std::hypot(x - track.x, y - track.y) : 0.0;

    if (moved > JUMP_LIMIT) {
        moved = 0.0;
    }

    // An attachment: the worm takes hold of a rope, from its rope shot or
    // flying after letting go; or its run begins with it already hanging.
    bool attached = state == sim::WormState::NINJA_ROPE && track.state != sim::WormState::NINJA_ROPE;
    // A run begins in the hands of the worm's player: in its team's turn,
    // before the turn's end.
    const bool in_hand = !turn_ended_ && (turn_team_ == 0 || turn_team_ == key.first);

    if (on_rope(state) && !track.run && in_hand) {
        track.run = RopeRun{.start = step_, .end = step_, .team = key.first, .worm = key.second};
        track.run_last_rope = step_;
        attached = state == sim::WormState::NINJA_ROPE;
    }

    if (track.run) {
        RopeRun& run = *track.run;
        const bool rope = on_rope(state);
        const bool air = in_air(state);

        if (rope || air) {
            run.end = step_;
            run.path += moved;

            if (speed <= JUMP_LIMIT) {
                run.top_speed = std::max(run.top_speed, speed);
            }
        }

        if (attached) {
            ++run.attachments;
        }

        if (state == sim::WormState::NINJA_ROPE) {
            ++run.rope_steps;
        }

        if (rope) {
            track.run_last_rope = step_;
        }

        if (!(rope || air) || step_ - track.run_last_rope > OFF_ROPE_STEPS) {
            close_run(track);
        }
    }

    if (state == sim::WormState::NINJA_ROPE) {
        track.last_rope = step_;
    }

    if (in_air(state)) {
        track.last_air = step_;
    }

    if (state == sim::WormState::DROWNING && track.state != sim::WormState::DROWNING) {
        facts_.drownings.push_back({.step = step_, .team = key.first, .worm = key.second});
    }

    track.state = state;
    track.seen = true;
    track.x = x;
    track.y = y;
}

void Recorder::follow_projectile(std::uint32_t id, std::int32_t team, std::int32_t worm,
                                 const sim::EntityBlock& block) {
    const double x = pixels(block.x);
    const double y = pixels(block.y);
    const double speed_x = pixels(block.speed_x);
    const double speed_y = pixels(block.speed_y);
    auto [found, fresh] = in_flight_.try_emplace(id);
    InFlight& shot = found->second;

    if (fresh) {
        shot.flight = Flight{.first = step_, .team = team, .worm = worm, .start_x = x, .start_y = y};
    } else {
        const double before = std::hypot(shot.speed_x, shot.speed_y);
        const double now = std::hypot(speed_x, speed_y);
        const double turned = shot.speed_x * speed_x + shot.speed_y * speed_y;

        if (before > BOUNCE_SPEED_BEFORE && now > BOUNCE_SPEED_AFTER && turned < BOUNCE_COSINE * before * now) {
            ++shot.flight.bounces;
        }
    }

    shot.flight.last = step_;
    shot.flight.end_x = x;
    shot.flight.end_y = y;
    shot.speed_x = speed_x;
    shot.speed_y = speed_y;
    shot.seen = true;
}

// A projectile not seen in this step has landed.
void Recorder::land_flights() {
    for (auto it = in_flight_.begin(); it != in_flight_.end();) {
        if (!it->second.seen) {
            facts_.flights.push_back(it->second.flight);
            it = in_flight_.erase(it);
        } else {
            it->second.seen = false;
            ++it;
        }
    }
}

// A worm dies when its record's health reaches 0 or it starts drowning; its
// record names its killer.
void Recorder::note_deaths(const sim::MatchState& state) {
    const sim::TeamRegion& region = state.data.teams;

    for (std::int32_t team = 1; team <= facts_.team_count; ++team) {
        const sim::TeamRecord& record = region.teams.at(static_cast<std::size_t>(team - 1));
        const std::int32_t worm_count =
            std::clamp(record.worm_count, 0, static_cast<std::int32_t>(record.worms.size()));

        for (std::int32_t worm = 1; worm <= worm_count; ++worm) {
            const sim::WormRecord& worm_record = record.worms.at(static_cast<std::size_t>(worm - 1));
            Track& track = tracks_[{team, worm}];
            const bool drowning = track.state == sim::WormState::DROWNING;

            if (track.dead || (worm_record.health > 0 && !drowning)) {
                continue;
            }

            track.dead = true;
            ++current().deaths;
            facts_.deaths.push_back({.step = step_,
                                     .team = team,
                                     .worm = worm,
                                     .killer_team = static_cast<std::int32_t>(worm_record.killer_team),
                                     .killer_worm = static_cast<std::int32_t>(worm_record.killer_slot),
                                     .drowned = drowning});
        }
    }
}

// A run that never hung on the rope (a rope shot that missed) is no run.
void Recorder::close_run(Track& track) {
    if (track.run && track.run->rope_steps > 0) {
        facts_.rope_runs.push_back(*track.run);
    }

    track.run.reset();
}

void Recorder::close_runs() {
    for (auto& [key, track] : tracks_) {
        close_run(track);
    }
}

}  // namespace wh::highlights

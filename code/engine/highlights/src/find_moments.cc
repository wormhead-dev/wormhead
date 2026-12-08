// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/highlights/find_moments.hh>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <optional>
#include <set>
#include <span>
#include <utility>
#include <vector>

namespace wh::highlights {

namespace {

using ids::Weapon;

// A use within this many steps of the worm hanging on a rope was fired from
// the rope; else, within this many of it being off the ground, in mid-air.
constexpr std::size_t FROM_ROPE_STEPS = 12;
constexpr std::size_t FROM_AIR_STEPS = 12;
// A hit within this many steps of its worm starting to drown is the water's.
constexpr std::size_t DROWNING_STEPS = 3;
// A kill goes to the killer's last shot at most this long before it, and
// not once the turn after that shot's is this far along.
constexpr std::size_t KILL_AFTER_SHOT_STEPS = 30 * STEPS_PER_SECOND;
constexpr std::size_t KILL_AFTER_TURN_STEPS = 5 * STEPS_PER_SECOND;
// A projectile is a use's when its worm launches it this soon after.
constexpr std::size_t LAUNCH_STEPS = 3;
// Three kills or more, the last more than ten seconds after the shot: a chain.
constexpr std::int32_t CHAIN_KILLS = 3;
constexpr std::size_t CHAIN_STEPS = 10 * STEPS_PER_SECOND;

// A shot's score.
constexpr double SHOT_KILL = 45.0;
constexpr double SHOT_DROWNED = 15.0;
constexpr double SHOT_EXTRA_KILL = 30.0;
constexpr double SHOT_DISTANCE_PER_POINT = 25.0;
constexpr double SHOT_DISTANCE_MOST = 40.0;
constexpr double SHOT_BOUNCE = 8.0;
constexpr std::int32_t SHOT_BOUNCES_MOST = 4;
constexpr double SHOT_FROM_ROPE = 45.0;
constexpr double SHOT_IN_AIR = 25.0;

// A turn's score.
constexpr std::int32_t TURN_KILLS_LEAST = 2;
constexpr double TURN_KILL = 60.0;
constexpr double TURN_DROWNED = 10.0;

// A rope run is a stunt from this many attachments, or when what its worm
// fired from the rope hurt or killed.
constexpr std::int32_t ROPE_ATTACHMENTS_LEAST = 5;
// A rope stunt's score.
constexpr double ROPE_ATTACHMENT = 3.0;
constexpr double ROPE_PATH_PER_POINT = 150.0;
constexpr double ROPE_FIRED_KILL = 45.0;
// What the worm fires up to this long after its run ends is from the run.
constexpr std::size_t ROPE_FIRED_AFTER_STEPS = 10;

// A second's business.
constexpr std::int32_t BUSY_EXPLOSIONS_MOST = 10;
constexpr double BUSY_EXPLOSION = 3.0;
constexpr double BUSY_DAMAGE_PER_POINT = 10.0;
constexpr double BUSY_DEATH = 8.0;
constexpr std::int32_t BUSY_MOVING_MOST = 30;
constexpr double BUSY_MOVING_PER_POINT = 3.0;
constexpr std::int32_t BUSY_PROJECTILES_MOST = 20;
constexpr double BUSY_PROJECTILE = 1.5;
constexpr double BUSY_WORM_MOVING = 3.0;
constexpr std::int32_t BUSY_FIRES_MOST = 20;
constexpr double BUSY_FIRES_PER_POINT = 4.0;
constexpr std::size_t BUSY_SECONDS = 8;
constexpr std::size_t BUSY_STRETCHES = 3;
// A stretch is busy when its explosions, damage and deaths alone score this.
constexpr double BUSY_ACTION_LEAST = 15.0;

// Moves and tools: no shots.
constexpr auto UTILITIES = std::to_array({
    Weapon::NONE,         Weapon::NINJA_ROPE,      Weapon::BUNGEE,     Weapon::PARACHUTE,   Weapon::TELEPORT,
    Weapon::GIRDER,       Weapon::BRIDGEKIT,       Weapon::SKIP_GO,    Weapon::SURRENDER,   Weapon::SELECT_WORM,
    Weapon::FREEZE,       Weapon::JET_PACK,        Weapon::LOWGRAVITY, Weapon::FASTWALK,    Weapon::LASERSIGHT,
    Weapon::INVISIBILITY, Weapon::DAMAGEX2,        Weapon::CRATESPY,   Weapon::DOUBLE_TIME, Weapon::CRATE_SHOWER,
    Weapon::BLOW_TORCH,   Weapon::PNEUMATIC_DRILL, Weapon::SCALES,
});

// Thrown to bounce: their bounces score.
constexpr auto GRENADES = std::to_array({
    Weapon::GRENADE,
    Weapon::CLUSTER_BOMB,
    Weapon::BANANA_BOMB,
    Weapon::HOLY_GRENADE,
    Weapon::MB_BOMB,
    Weapon::SUPER_BANANA,
});

bool utility(Weapon weapon) { return std::ranges::contains(UTILITIES, weapon); }

bool grenade(Weapon weapon) { return std::ranges::contains(GRENADES, weapon); }

bool within(std::optional<std::size_t> steps, std::size_t limit) { return steps.has_value() && *steps <= limit; }

// One use, with what the scoring finds it did.
struct Scored {
    const WeaponUse* use = nullptr;
    std::size_t turn = 0;
    bool from_rope = false;
    bool in_air = false;
    std::int32_t damage = 0;
    std::set<std::pair<std::int32_t, std::int32_t>> hurt;
    std::vector<const Death*> kills;
    std::vector<const Flight*> flights;
    std::size_t last_hit = 0;  // the step of the last hit it was given
};

class Scoring {
public:
    explicit Scoring(const Facts& facts) : facts_(facts) {
        for (const WeaponUse& use : facts.uses) {
            Scored& scored = scored_.emplace_back();
            scored.use = &use;
            scored.turn = turn_of(use.step);
            scored.from_rope = within(use.since_rope, FROM_ROPE_STEPS);
            scored.in_air = !scored.from_rope && within(use.since_air, FROM_AIR_STEPS);
        }

        credit_hits();
        credit_kills();
        credit_flights();
    }

    [[nodiscard]] std::vector<Moment<Shot>> shots() const;
    [[nodiscard]] std::vector<Moment<TurnKills>> turns() const;
    [[nodiscard]] std::vector<Moment<RopeStunt>> rope_stunts() const;
    [[nodiscard]] std::vector<Moment<BusyStretch>> busy_stretches() const;

private:
    // Turns that started at or before `step`: its turn, counted from 1.
    [[nodiscard]] std::size_t turn_of(std::size_t step) const {
        return static_cast<std::size_t>(std::ranges::upper_bound(facts_.turns, step, {}, &TurnStart::step) -
                                        facts_.turns.begin());
    }

    // Where the turn after `turn` starts.
    [[nodiscard]] std::size_t turn_end(std::size_t turn) const {
        return turn < facts_.turns.size() ? facts_.turns[turn].step : facts_.steps;
    }

    [[nodiscard]] std::int32_t alliance(std::int32_t team) const {
        if (team < 1 || team > static_cast<std::int32_t>(MAX_TEAMS)) {
            return std::numeric_limits<std::int32_t>::min();
        }

        return facts_.alliances.at(static_cast<std::size_t>(team - 1));
    }

    [[nodiscard]] bool enemies(std::int32_t team, std::int32_t other) const {
        return alliance(team) != alliance(other);
    }

    [[nodiscard]] bool drowning_loss(const Hit& hit) const {
        return std::ranges::any_of(facts_.drownings, [&](const Drowning& drowning) {
            const std::size_t apart = hit.step > drowning.step ? hit.step - drowning.step : drowning.step - hit.step;
            return drowning.team == hit.team && drowning.worm == hit.worm && apart <= DROWNING_STEPS;
        });
    }

    // The turn's last shot at or before `step`: a move or a tool after it
    // does not take its damage away.
    Scored* shot_before(std::size_t step) {
        const std::size_t turn = turn_of(step);
        Scored* found = nullptr;

        for (Scored& scored : scored_) {
            if (scored.turn == turn && scored.use->step <= step && !utility(scored.use->weapon)) {
                found = &scored;
            }
        }

        return found;
    }

    void credit_hits() {
        for (const Hit& hit : facts_.hits) {
            if (!hit.counts || hit.after_turn || drowning_loss(hit)) {
                continue;
            }

            Scored* scored = shot_before(hit.step);

            if (scored != nullptr && enemies(hit.team, scored->use->team)) {
                scored->damage += hit.amount;
                scored->hurt.emplace(hit.team, hit.worm);
                scored->last_hit = std::max(scored->last_hit, hit.step);
            }
        }
    }

    void credit_kills() {
        for (const Death& death : facts_.deaths) {
            if (death.killer_team == 0 || !enemies(death.team, death.killer_team)) {
                continue;
            }

            Scored* best = nullptr;

            for (Scored& scored : scored_) {
                const WeaponUse& use = *scored.use;

                if (use.team == death.killer_team && use.worm == death.killer_worm && !utility(use.weapon) &&
                    use.step <= death.step && death.step - use.step <= KILL_AFTER_SHOT_STEPS) {
                    best = &scored;
                }
            }

            if (best != nullptr && death.step <= turn_end(best->turn) + KILL_AFTER_TURN_STEPS) {
                best->kills.push_back(&death);
            }
        }
    }

    void credit_flights() {
        for (const Flight& flight : facts_.flights) {
            const std::size_t turn = turn_of(flight.first);
            const auto owner = std::ranges::find_if(scored_, [&](const Scored& scored) {
                const WeaponUse& use = *scored.use;
                return scored.turn == turn && use.team == flight.team && use.worm == flight.worm &&
                       use.step <= flight.first && flight.first <= use.last + LAUNCH_STEPS;
            });

            if (owner != scored_.end()) {
                owner->flights.push_back(&flight);
            }
        }
    }

    const Facts& facts_;
    std::vector<Scored> scored_;
};

double distance_of(const Flight& flight) {
    return std::hypot(flight.end_x - flight.start_x, flight.end_y - flight.start_y);
}

std::int32_t drowned_of(std::span<const Death* const> kills) {
    return static_cast<std::int32_t>(std::ranges::count_if(kills, [](const Death* death) { return death->drowned; }));
}

// Best first; equal scores stay in the order they happened.
template <class What>
void rank(std::vector<Moment<What>>& moments) {
    std::ranges::stable_sort(
        moments, [](const Moment<What>& left, const Moment<What>& right) { return left.score > right.score; });
}

std::vector<Moment<Shot>> Scoring::shots() const {
    std::vector<Moment<Shot>> moments;

    for (const Scored& scored : scored_) {
        const WeaponUse& use = *scored.use;
        const auto kills = static_cast<std::int32_t>(scored.kills.size());

        if (utility(use.weapon) || (scored.damage == 0 && kills == 0)) {
            continue;
        }

        Shot shot{.weapon = use.weapon,
                  .from_rope = scored.from_rope,
                  .in_air = scored.in_air,
                  .damage = scored.damage,
                  .enemies_hurt = static_cast<std::int32_t>(scored.hurt.size()),
                  .kills = kills,
                  .drowned = drowned_of(scored.kills)};
        // It lasts until its last bullet, its last hit, its last kill and its
        // projectile's landing.
        std::size_t to = std::max({use.step, use.last, scored.last_hit});

        for (const Death* death : scored.kills) {
            to = std::max(to, death->step);
        }

        shot.chain = kills >= CHAIN_KILLS && to - use.step > CHAIN_STEPS;
        const auto farthest = std::ranges::max_element(scored.flights, [](const Flight* left, const Flight* right) {
            return distance_of(*left) < distance_of(*right);
        });

        if (farthest != scored.flights.end()) {
            const Flight& flight = **farthest;
            shot.distance = distance_of(flight);
            shot.bounces = flight.bounces;
            shot.flight_steps = flight.last - flight.first;
            to = std::max(to, flight.last);
        }

        double score = shot.damage + SHOT_KILL * kills + SHOT_DROWNED * shot.drowned +
                       SHOT_EXTRA_KILL * std::max(0, kills - 1) +
                       std::min(SHOT_DISTANCE_MOST, shot.distance / SHOT_DISTANCE_PER_POINT);

        if (grenade(use.weapon)) {
            score += SHOT_BOUNCE * std::min(shot.bounces, SHOT_BOUNCES_MOST);
        }

        if (shot.from_rope) {
            score += SHOT_FROM_ROPE;
        } else if (shot.in_air) {
            score += SHOT_IN_AIR;
        }

        moments.push_back({.from = use.step,
                           .to = to,
                           .turn = scored.turn,
                           .team = use.team,
                           .worm = use.worm,
                           .score = score,
                           .what = shot});
    }

    rank(moments);
    return moments;
}

std::vector<Moment<TurnKills>> Scoring::turns() const {
    std::vector<Moment<TurnKills>> moments;

    for (std::size_t turn = 1; turn <= facts_.turns.size(); ++turn) {
        const std::int32_t team = facts_.turns[turn - 1].team;
        TurnKills kills;
        std::set<std::int32_t> shooters;

        for (const Scored& scored : scored_) {
            if (scored.turn != turn || scored.use->team != team) {
                continue;
            }

            if (!scored.kills.empty()) {
                shooters.insert(scored.use->worm);
                kills.kills += static_cast<std::int32_t>(scored.kills.size());
                kills.drowned += drowned_of(scored.kills);
            }

            if (!utility(scored.use->weapon) &&
                std::ranges::find(kills.weapons, scored.use->weapon) == kills.weapons.end()) {
                kills.weapons.push_back(scored.use->weapon);
            }
        }

        if (kills.kills < TURN_KILLS_LEAST) {
            continue;
        }

        const double score = TURN_KILL * kills.kills + TURN_DROWNED * kills.drowned;
        moments.push_back({.from = facts_.turns[turn - 1].step,
                           .to = turn_end(turn),
                           .turn = turn,
                           .team = team,
                           .worm = shooters.size() == 1 ? *shooters.begin() : 0,
                           .score = score,
                           .what = std::move(kills)});
    }

    rank(moments);
    return moments;
}

std::vector<Moment<RopeStunt>> Scoring::rope_stunts() const {
    std::vector<Moment<RopeStunt>> moments;

    for (const RopeRun& run : facts_.rope_runs) {
        RopeStunt stunt{.attachments = run.attachments, .path = run.path, .top_speed = run.top_speed, .fired = {}};

        for (const Scored& scored : scored_) {
            const WeaponUse& use = *scored.use;

            if (use.team == run.team && use.worm == run.worm && use.step >= run.start &&
                use.step <= run.end + ROPE_FIRED_AFTER_STEPS && !utility(use.weapon) && scored.from_rope) {
                stunt.fired.push_back(use.weapon);
                stunt.fired_damage += scored.damage;
                stunt.fired_kills += static_cast<std::int32_t>(scored.kills.size());
            }
        }

        if (run.attachments < ROPE_ATTACHMENTS_LEAST && stunt.fired_damage == 0 && stunt.fired_kills == 0) {
            continue;
        }

        const double score = ROPE_ATTACHMENT * run.attachments + run.path / ROPE_PATH_PER_POINT + run.top_speed +
                             stunt.fired_damage + ROPE_FIRED_KILL * stunt.fired_kills;
        moments.push_back({.from = run.start,
                           .to = run.end,
                           .turn = turn_of(run.start),
                           .team = run.team,
                           .worm = run.worm,
                           .score = score,
                           .what = std::move(stunt)});
    }

    rank(moments);
    return moments;
}

// What blew up, was hurt and died in a second: its part of the business.
double action(const Second& second) {
    return BUSY_EXPLOSION * std::min(second.explosions, BUSY_EXPLOSIONS_MOST) + second.damage / BUSY_DAMAGE_PER_POINT +
           BUSY_DEATH * second.deaths;
}

double business(const Second& second) {
    return action(second) + std::min(second.most_moving, BUSY_MOVING_MOST) / BUSY_MOVING_PER_POINT +
           BUSY_PROJECTILE * std::min(second.most_projectiles, BUSY_PROJECTILES_MOST) +
           BUSY_WORM_MOVING * second.most_worms_moving +
           std::min(second.most_fires, BUSY_FIRES_MOST) / BUSY_FIRES_PER_POINT;
}

std::vector<Moment<BusyStretch>> Scoring::busy_stretches() const {
    std::vector<Moment<BusyStretch>> moments;
    const std::vector<Second>& seconds = facts_.seconds;

    if (seconds.size() < BUSY_SECONDS) {
        return moments;
    }

    std::vector<std::pair<double, std::size_t>> ranked;

    for (std::size_t first = 0; first + BUSY_SECONDS <= seconds.size(); ++first) {
        double value = 0.0;
        double acted = 0.0;

        for (std::size_t second = first; second < first + BUSY_SECONDS; ++second) {
            value += business(seconds[second]);
            acted += action(seconds[second]);
        }

        if (acted >= BUSY_ACTION_LEAST) {
            ranked.emplace_back(value, first);
        }
    }

    std::ranges::stable_sort(ranked, [](const auto& left, const auto& right) { return left.first > right.first; });
    std::vector<std::size_t> taken;

    for (const auto& [value, first] : ranked) {
        if (taken.size() == BUSY_STRETCHES) {
            break;
        }

        if (std::ranges::any_of(taken, [&](std::size_t other) {
                return (first > other ? first - other : other - first) < BUSY_SECONDS;
            })) {
            continue;
        }

        taken.push_back(first);
        BusyStretch stretch;

        for (std::size_t second = first; second < first + BUSY_SECONDS; ++second) {
            const Second& part = seconds[second];
            stretch.explosions += part.explosions;
            stretch.damage += part.damage;
            stretch.deaths += part.deaths;
            stretch.most_moving = std::max(stretch.most_moving, part.most_moving);
            stretch.most_projectiles = std::max(stretch.most_projectiles, part.most_projectiles);
            stretch.most_worms_moving = std::max(stretch.most_worms_moving, part.most_worms_moving);
        }

        const std::size_t from = first * STEPS_PER_SECOND;
        moments.push_back({.from = from,
                           .to = std::min(facts_.steps, (first + BUSY_SECONDS) * STEPS_PER_SECOND),
                           .turn = turn_of(from),
                           .team = 0,
                           .worm = 0,
                           .score = value,
                           .what = stretch});
    }

    return moments;
}

}  // namespace

Moments find_moments(const Facts& facts) {
    const Scoring scoring(facts);
    return {.shots = scoring.shots(),
            .turns = scoring.turns(),
            .rope_stunts = scoring.rope_stunts(),
            .busy_stretches = scoring.busy_stretches()};
}

}  // namespace wh::highlights

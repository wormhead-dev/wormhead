// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/sim/state/transient_image.hh>

#include <cstddef>
#include <format>
#include <map>
#include <string_view>
#include <variant>

namespace wh::sim {

namespace {

// Calls visit(name, field) for every plain field of the transient fields, in
// the order describe() lists them. Image is const or not.
template <typename Fields, typename Visit>
void visit_fields(Fields& fields, const Visit& visit) {
    visit("lose-control timer", fields.lose_control_timer);
    visit("drowning worms", fields.drowning_worms);
    visit("replay wanted", fields.replay_wanted);
    visit("queued team reaction", fields.queued_team_reaction);
    visit("announce pending", fields.announce_pending);
    visit("sudden death begun", fields.sudden_death_begun);
    visit("aim levelled", fields.aim_levelled);
    visit("crate count", fields.crate_count);
    visit("weapon load", fields.weapon_load);
    visit("placement random", fields.placement_random);
    visit("collision cache shape", fields.collision_cache.shape);
    visit("collision cache layers", fields.collision_cache.collides_with);
    visit("collision cache x", fields.collision_cache.x);
    visit("collision cache y", fields.collision_cache.y);
    // The camera's boxes (not its level, which the frontend also moves).
    const auto box = [&](const std::string& name, auto& place) {
        visit(name + " used", place.used);
        visit(name + " left", place.left);
        visit(name + " top", place.top);
        visit(name + " right", place.right);
        visit(name + " bottom", place.bottom);
    };
    box("camera set box", fields.camera_focus.set);

    for (std::size_t reason = 0; reason < fields.camera_focus.by_reason.size(); ++reason) {
        box(std::format("camera reason {} box", reason), fields.camera_focus.by_reason[reason]);
    }

    visit("cursor x", fields.cursor.x);
    visit("cursor y", fields.cursor.y);
    // The recordings name these values "board".
    auto& queue = fields.lines;
    visit("board head", queue.head);
    visit("board tail", queue.tail);
    visit("board state", queue.state);
    visit("board hold", queue.hold_ms);
    visit("board fade", queue.fade);

    for (std::size_t line = 0; line < queue.long_hold.size(); ++line) {
        visit(std::format("board line {} long hold", line), queue.long_hold[line]);
    }

    auto& sync = fields.sync;
    visit("sync computer turn", sync.computer_turn);
    visit("sync snapshot frame", sync.snapshot_frame);
    visit("sync ready", sync.ready);
    visit("sync snapshot taken", sync.snapshot_taken);
    visit("sync replay requested", sync.replay_requested);
    visit("sync replaying", sync.replaying);
    visit("sync replay slowdown over", sync.replay_slowdown_over);
    visit("replay log write", fields.replay_log.write);
    visit("replay log read", fields.replay_log.read);
    auto& active = fields.active_teams;
    visit("active teams", active.count);
    visit("active teams with a player", active.with_player);
    visit("active local teams", active.local);
    visit("active remote teams", active.remote);
    visit("active last team", active.last_team);
    visit("active last player", active.last_player);
    auto& presence = fields.presence;

    for (std::size_t player = 0; player < PARTICIPANT_SLOTS; ++player) {
        visit(std::format("player {} left", player), presence.left_reason[player]);
        visit(std::format("player {} in match", player), presence.in_match[player]);
        visit(std::format("player {} connected", player), presence.connected[player]);
        visit(std::format("player {} leave noted", player), presence.leave_noted[player]);
        visit(std::format("player {} host mark", player), presence.host_marks[player]);
    }

    visit("host", presence.host);
    const auto list = [&](const std::string& name, auto& entries) {
        visit(name + " count", entries.count);

        for (std::size_t index = 0; index < entries.entries.size(); ++index) {
            visit(std::format("{} entry {}", name, index), entries.entries[index]);
        }

        visit(name + " swap", entries.swap_index);
        visit(name + " swap progress", entries.swap_progress);
        visit(name + " drop", entries.drop_state);
        visit(name + " drop index", entries.drop_index);
        visit(name + " drop progress", entries.drop_progress);
        visit(name + " drop velocity", entries.drop_velocity);
        visit(name + " skip bounce", entries.skip_bounce);
    };
    // The recordings name these values "panel".
    list("panel", fields.standings.alliances);

    for (std::size_t slot = 0; slot < fields.standings.teams.size(); ++slot) {
        visit(std::format("panel alliance {}", slot), fields.standings.alliance_of[slot]);
        list(std::format("panel alliance {} teams", slot), fields.standings.teams[slot]);
    }
}

template <typename Team, typename Visit>
void visit_team(const std::string& prefix, Team& team, const Visit& visit) {
    auto& traits = team.weapon_traits;
    visit(prefix + " shows fuse", traits.shows_fuse);
    visit(prefix + " shows bounce", traits.shows_bounce);
    visit(prefix + " aims at point", traits.aims_at_point);
    visit(prefix + " aims with direction", traits.aims_with_direction);
    visit(prefix + " charges power", traits.charges_power);
    visit(prefix + " aims at target", traits.aims_at_target);
    visit(prefix + " uses cursor", traits.uses_cursor);
    visit(prefix + " detonates", traits.detonates);
    visit(prefix + " stopped shots", team.stopped_shots);
    visit(prefix + " aim weapon", team.aim_weapon);
    visit(prefix + " aim shown", team.aim_shown);
}

template <typename Image, typename Visit>
void visit_image(Image& image, const Visit& visit) {
    visit_fields(image.fields, visit);

    for (std::size_t team = 0; team < image.teams.size(); ++team) {
        visit_team(std::format("team {}", team + 1), image.teams[team], visit);
    }
}

std::int64_t value_of(math::Fixed field) { return field.raw(); }

std::int64_t value_of(math::Lcg field) { return field.state(); }

template <typename Integer>
std::int64_t value_of(Integer field) {
    return static_cast<std::int64_t>(field);
}

void set_value(math::Fixed& field, std::int64_t value) {
    field = math::Fixed::from_raw(static_cast<std::int32_t>(value));
}

void set_value(math::Lcg& field, std::int64_t value) { field = math::Lcg(static_cast<std::uint32_t>(value)); }

template <typename Integer>
void set_value(Integer& field, std::int64_t value) {
    field = static_cast<Integer>(value);
}

}  // namespace

TransientImage transient_of(const MatchState& state) {
    TransientImage image;
    image.fields = state.transient;
    image.fields.collision_cache.entity = NO_OBJECT;
    const CollisionCache& cache = state.transient.collision_cache;
    const SlotList& entities = state.world.entities;
    for (std::size_t index = 0; index < entities.size(); ++index) {
        const ObjectId id = entities[index];
        const auto* const node = id == NO_OBJECT ? nullptr : state.objects.find(id);
        const auto* const worm = node == nullptr ? nullptr : std::get_if<Worm>(&node->kind);
        image.looks.push_back(worm != nullptr && worm->look_requested != 0 ? 1 : 0);

        if (node == nullptr) {
            image.overlaps.push_back(2);
            continue;
        }

        if (id == cache.entity) {
            image.cache_entity = static_cast<std::int32_t>(index);
        }

        std::uint8_t overlap = 0;
        std::visit(
            [&](const auto& object) {
                if constexpr (requires { object.entity.broadphase_overlap; }) {
                    overlap = object.entity.broadphase_overlap ? 1 : 0;
                }
            },
            node->kind);
        image.overlaps.push_back(overlap);
    }

    if (image.cache_entity < 0) {
        image.fields.collision_cache = {};
    }

    if (const auto* const root = state.objects.find(state.objects.root())) {
        for (const ObjectId child : root->children.slots()) {
            const auto* const node = state.objects.find(child);
            if (node == nullptr || node->removed) {
                continue;
            }

            if (const auto* const team = std::get_if<Team>(&node->kind)) {
                image.teams.push_back(team->transient);
            }
        }
    }

    return image;
}

void apply_transient(MatchState& state, const TransientImage& image) {
    state.transient = image.fields;
    state.transient.collision_cache.entity = NO_OBJECT;
    const SlotList& entities = state.world.entities;
    for (std::size_t index = 0; index < entities.size() && index < image.overlaps.size(); ++index) {
        const ObjectId id = entities[index];
        auto* const node = id == NO_OBJECT ? nullptr : state.objects.find(id);
        if (node == nullptr) {
            continue;
        }

        if (static_cast<std::int32_t>(index) == image.cache_entity) {
            state.transient.collision_cache.entity = id;
        }

        if (auto* const worm = std::get_if<Worm>(&node->kind); worm != nullptr && index < image.looks.size()) {
            worm->look_requested = image.looks[index];
        }

        std::visit(
            [&](auto& object) {
                if constexpr (requires { object.entity.broadphase_overlap; }) {
                    object.entity.broadphase_overlap = image.overlaps[index] == 1;
                }
            },
            node->kind);
    }

    std::size_t next = 0;

    if (auto* const root = state.objects.find(state.objects.root())) {
        for (const ObjectId child : root->children.slots()) {
            auto* const node = state.objects.find(child);
            if (node == nullptr) {
                continue;
            }

            if (auto* const team = std::get_if<Team>(&node->kind)) {
                if (next < image.teams.size()) {
                    team->transient = image.teams[next];
                }

                ++next;
            }
        }
    }
}

std::vector<NamedValue> describe(const TransientImage& image) {
    std::vector<NamedValue> values;
    visit_image(image, [&](const std::string& name, const auto& field) { values.emplace_back(name, value_of(field)); });
    return values;
}

std::vector<std::string> assign(TransientImage& image, std::span<const NamedValue> values) {
    std::map<std::string, std::int64_t, std::less<>> wanted(values.begin(), values.end());
    visit_image(image, [&](const std::string& name, auto& field) {
        if (const auto found = wanted.find(name); found != wanted.end()) {
            set_value(field, found->second);
            wanted.erase(found);
        }
    });
    std::vector<std::string> unknown;
    unknown.reserve(wanted.size());

    for (const auto& [name, value] : wanted) {
        unknown.push_back(name);
    }

    return unknown;
}

}  // namespace wh::sim

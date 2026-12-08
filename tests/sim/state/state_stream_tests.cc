// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/sim/state/state_stream.hh>

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstring>
#include <span>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

using namespace wh::sim;

namespace {

constexpr std::int32_t VERSION = 503;
constexpr std::int32_t MARKED_X = 0x12345678;

// A small match with every kind the stream carries: the manager, the
// landscape entity, listener 0x19, a team with two worms, listeners 0x18 and
// 0x17, and listener 0x1B with two decor sprites.
struct Builder {
    MatchState state{};
    ObjectId root;
    ObjectId first_worm;
    ObjectId second_worm;
    ObjectId landscape;
    ObjectId grave;

    Builder() {
        state.settings.logic_version = VERSION;
        state.data.frame.frame = 1234;
        state.data.frame.water_level = 1020;
        state.data.handles.capacity = HANDLE_SLOTS;
        state.data.handles.free_slots[0] = 7;
        state.data.handles.free_slots[HANDLE_SLOTS - 1] = 9;
        state.data.handles.free_slot_count = 2;
        state.data.handles.next_handle = 3;
        state.data.random.match_random = 0xDEADBEEF;
        state.data.teams.teams[0].worm_count = 2;
        state.data.alliance_turns[5] = 1;
        state.world.water.wind = -40;
        state.world.settling.damp_below = wh::math::Fixed::from_raw(0x6666);
        state.frame_time_scale = 50;

        root = state.objects.add_root(Manager{});
        state.objects.get<Manager>(root).frame.quake = wh::math::Fixed::from_raw(17);

        LandscapeEntity land{};
        land.keys = {.first = 0, .second = 1};
        land.entity.block.layer = Layer::LANDSCAPE;
        land.block.map_width = 1920;
        landscape = state.objects.add(root, land);

        const ObjectId drops = state.objects.add(root, listener(0x19));
        (void)drops;
        Team team{};
        team.keys = {.first = 1, .second = 21};
        team.block.team = 1;
        team.block.worm_bag[0] = 2;
        team.unhashed.cursor_way = 1;
        team.unhashed.mark_kept = -1;
        const ObjectId team_id = state.objects.add(root, team);
        first_worm = state.objects.add(team_id, worm(1));
        second_worm = state.objects.add(team_id, worm(2));
        Gravestone gravestone{};
        gravestone.entity.block.layer = Layer::GRAVESTONES;
        gravestone.block.team = 1;
        gravestone.block.spin = -3;
        grave = state.objects.add(team_id, gravestone);
        state.objects.add(root, listener(0x18));
        state.objects.add(root, listener(0x17));
        const ObjectId decor_owner = state.objects.add(root, listener(0x1B));

        for (int index = 0; index < 2; ++index) {
            Decor decor{};
            decor.block.sprite = 616 + index;
            state.objects.add(decor_owner, decor);
        }

        // The world lists: all entities in creation order, each in its layer.
        for (const ObjectId id : {landscape, first_worm, second_worm, grave}) {
            state.world.entities.append(id);
        }

        state.world.layers[13].append(grave);
        state.world.layers[1].append(landscape);
        state.world.layers[2].append(first_worm);
        state.world.layers[2].append(second_worm);
    }

    static EventListener listener(std::uint8_t kind) {
        EventListener result{};
        result.keys = {.first = 0, .second = kind};
        result.passes[2] = 1;
        return result;
    }

    static Worm worm(std::uint32_t slot) {
        Worm result{};
        result.keys = {.first = static_cast<std::uint8_t>(16 + slot), .second = 2};
        result.entity.block.layer = Layer::STANDING_WORMS;
        result.entity.block.x = wh::math::Fixed::from_raw(slot == 1 ? MARKED_X : 0x10000);
        result.block.team = 1;
        result.block.slot = slot;
        result.animation.glyph = 0x26C;
        result.unhashed.idle_x = static_cast<std::int32_t>(slot);
        return result;
    }

    Worm& worm_at(ObjectId id) { return state.objects.get<Worm>(id); }
};

std::size_t find_dword(std::span<const std::uint8_t> bytes, std::int32_t value) {
    std::array<std::uint8_t, 4> pattern{};
    std::memcpy(pattern.data(), &value, 4);
    const auto found = std::ranges::search(bytes, pattern);
    REQUIRE_FALSE(found.empty());
    return static_cast<std::size_t>(found.begin() - bytes.begin());
}

void write_dword(std::vector<std::uint8_t>& bytes, std::size_t at, std::int32_t value) {
    std::memcpy(bytes.data() + at, &value, 4);
}

StateLoadError error_of(const StateImage& image, const Settings& settings) {
    const auto result = read_state(image, settings);
    REQUIRE_FALSE(result.has_value());
    return result.error();
}

// Where the worm with the marked x has its entity block: x is 0x54 into it.
std::size_t marked_entity_block(const StateImage& image) { return find_dword(image.hashed, MARKED_X) - 0x54; }

}  // namespace

TEST_CASE("a state read back from its stream writes the same bytes", "[state stream]") {
    const Builder builder;
    const StateImage image = write_state(builder.state);
    const auto read = read_state(image, builder.state.settings);
    REQUIRE(read.has_value());
    CHECK(write_state(*read) == image);

    // What came back is the same match.
    CHECK(read->data.frame.frame == 1234u);
    CHECK(read->data.random.match_random == 0xDEADBEEFu);
    CHECK(read->data.handles.free_slots[HANDLE_SLOTS - 1] == 9u);
    CHECK(read->frame_time_scale == 50);
    CHECK(read->objects.size() == builder.state.objects.size());
    const auto* root = read->objects.find(read->objects.root());
    REQUIRE(root != nullptr);
    CHECK(std::get<Manager>(root->kind).frame.quake == wh::math::Fixed::from_raw(17));
    CHECK(root->children.size() == 6);
    CHECK(read->world.entities.size() == 4);
    CHECK(read->world.layers[13].size() == 1);
    CHECK(read->world.layers[2].size() == 2);
}

TEST_CASE("the stream opens with the frame block and puts '!' before the world", "[state stream]") {
    const Builder builder;
    const StateImage image = write_state(builder.state);
    std::uint32_t frame = 0;
    std::memcpy(&frame, image.hashed.data() + 4, 4);
    CHECK(frame == 1234u);
    // Frame block, the three registry arrays and their two counters, the
    // random block, the team region and the weapon-drop flags, then '!'.
    const std::size_t marker = 0x38 + std::size_t{3} * 4 * HANDLE_SLOTS + 8 + 0x101C + 0x2C10 + 0x18;
    CHECK(image.hashed[marker] == '!');
    // The world block is aligned after the unaligned marker, with 0xFF filler.
    CHECK(image.hashed[marker + 1] == 0xFF);
    std::int32_t water = 0;
    std::memcpy(&water, image.hashed.data() + marker + 4, 4);
    CHECK(water == 0);
    // The unhashed record opens with the world's settling thresholds.
    std::int32_t damp = 0;
    std::memcpy(&damp, image.unhashed.data(), 4);
    CHECK(damp == 0x6666);
}

TEST_CASE("hidden weapon-drop flags are left out of the stream", "[state stream]") {
    Builder builder;
    const std::size_t shown = write_state(builder.state).hashed.size();
    builder.state.settings.weapon_drop_flags_hidden = true;
    const StateImage image = write_state(builder.state);
    CHECK(image.hashed.size() == shown - 0x18);
    const auto read = read_state(image, builder.state.settings);
    REQUIRE(read.has_value());
    CHECK(read->data.alliance_turns[5] == 0);
    CHECK(write_state(*read) == image);
}

TEST_CASE("the tracked-object table ends the unhashed record when the scheme turns it on", "[state stream]") {
    Builder builder;
    const std::size_t without = write_state(builder.state).unhashed.size();
    builder.state.settings.tracked_objects = true;
    std::array<TrackedPair, TRACKED_PAIR_COUNT> pairs{};
    pairs[3] = {.first_worm = 17, .second_worm = 18, .value = 99};
    builder.state.tracked = pairs;
    const StateImage image = write_state(builder.state);
    CHECK(image.unhashed.size() == without + TRACKED_PAIR_COUNT * 8);
    const auto read = read_state(image, builder.state.settings);
    REQUIRE(read.has_value());
    REQUIRE(read->tracked.has_value());
    CHECK(read->tracked.value()[3].value == 99u);
    CHECK(write_state(*read) == image);
}

TEST_CASE("a projectile's planned arc follows its saved indices", "[state stream]") {
    Builder builder;
    Worm& worm = builder.worm_at(builder.first_worm);
    worm.entity.block.projectile_physics = 1;
    worm.entity.block.arc_steps = 2;
    worm.entity.arc = {{.flag = 1, .angle_change = 64}, {.flag = 0, .angle_change = -64}};
    const StateImage image = write_state(builder.state);
    const auto read = read_state(image, builder.state.settings);
    REQUIRE(read.has_value());
    CHECK(write_state(*read) == image);
}

TEST_CASE("a projectile in flight is read back under its listener and in its world lists", "[state stream]") {
    Builder builder;
    // Listener 0x19, the manager's second child, owns the match's projectiles.
    const ObjectId drops = builder.state.objects.at(builder.root).children[1];
    Projectile projectile{};
    projectile.entity.block.layer = Layer::PROJECTILES;
    projectile.entity.block.x = wh::math::Fixed::from_int(77);
    projectile.block.launch.team = 1;
    projectile.block.shot.flight = Flight::BALLISTIC;
    projectile.block.fuse_left_ms = 2980;
    const ObjectId id = builder.state.objects.add(drops, projectile);
    builder.state.world.entities.append(id);
    builder.state.world.layers[15].append(id);
    StateLayout layout;
    const StateImage image = write_state(builder.state, &layout);

    for (const std::string_view what : {"entity block", "world list indices", "projectile block"}) {
        INFO(what);
        CHECK(std::ranges::any_of(
            layout, [&](const StateSpan& span) { return span.what == what && span.object == "projectile of team 1"; }));
    }

    const auto read = read_state(image, builder.state.settings);
    REQUIRE(read.has_value());
    CHECK(write_state(*read) == image);
    const auto* listener = read->objects.find(read->objects.at(read->objects.root()).children[1]);
    REQUIRE(listener != nullptr);
    REQUIRE(listener->children.size() == 1);
    const auto* node = read->objects.find(listener->children[0]);
    REQUIRE(node != nullptr);
    const auto* shot = std::get_if<Projectile>(&node->kind);
    REQUIRE(shot != nullptr);
    CHECK(shot->entity.block.x == wh::math::Fixed::from_int(77));
    CHECK(shot->block.launch.team == 1);
    CHECK(shot->block.shot.flight == Flight::BALLISTIC);
    CHECK(shot->block.fuse_left_ms == 2980);
    // After the landscape, the two worms and the gravestone.
    CHECK(read->world.entities.index_of(node->id) == 4u);
    CHECK(read->world.layers[15].index_of(node->id) == 0u);
}

TEST_CASE("a crate is read back under its launcher with its whole block", "[state stream]") {
    Builder builder;
    const ObjectId drops = builder.state.objects.at(builder.root).children[1];
    Crate crate{};
    crate.entity.block.layer = Layer::CRATES;
    crate.block.handle_slot = 4;
    crate.block.contents.kind = CrateKind::HEALTH;
    crate.block.contents.choices.at(70) = {.weapon = Weapon::SHEEP_LAUNCHER, .weight = 9};
    crate.block.blown_up_by = 2;
    const ObjectId id = builder.state.objects.add(drops, crate);
    builder.state.world.entities.append(id);
    builder.state.world.layers[11].append(id);
    StateLayout layout;
    const StateImage image = write_state(builder.state, &layout);
    CHECK(std::ranges::any_of(
        layout, [](const StateSpan& span) { return span.what == "crate block" && span.object == "crate of kind 2"; }));
    const auto read = read_state(image, builder.state.settings);
    REQUIRE(read.has_value());
    CHECK(write_state(*read) == image);
    const auto* listener = read->objects.find(read->objects.at(read->objects.root()).children[1]);
    REQUIRE(listener != nullptr);
    REQUIRE(listener->children.size() == 1);
    const auto* box = std::get_if<Crate>(&read->objects.at(listener->children[0]).kind);
    REQUIRE(box != nullptr);
    CHECK(box->block.handle_slot == 4);
    CHECK(box->block.contents.choices.at(70).weight == 9);
    CHECK(box->block.blown_up_by == 2);
}

TEST_CASE("mines and oil drums are read back under the launcher with their whole blocks", "[state stream]") {
    Builder builder;
    const ObjectId launcher = builder.state.objects.at(builder.root).children[1];
    Mine mine{};
    mine.entity.block.layer = Layer::MINES;
    mine.block.launch.team = 2;
    mine.block.settings.strength = 50;
    mine.block.check_phase = 0x1234;
    OilDrum drum{};
    drum.entity.block.layer = Layer::OIL_DRUMS;
    drum.block.push_damage_limit = 50;
    drum.block.set_off_by = 1;
    const ObjectId mine_id = builder.state.objects.add(launcher, mine);
    const ObjectId drum_id = builder.state.objects.add(launcher, drum);
    for (const auto& [id, layer] : {std::pair{mine_id, 10U}, std::pair{drum_id, 17U}}) {
        builder.state.world.entities.append(id);
        builder.state.world.layers[layer].append(id);
    }

    StateLayout layout;
    const StateImage image = write_state(builder.state, &layout);
    CHECK(std::ranges::any_of(
        layout, [](const StateSpan& span) { return span.what == "mine block" && span.object == "mine of team 2"; }));
    CHECK(std::ranges::any_of(
        layout, [](const StateSpan& span) { return span.what == "oil drum block" && span.object == "oil drum"; }));
    const auto read = read_state(image, builder.state.settings);
    REQUIRE(read.has_value());
    CHECK(write_state(*read) == image);
    const auto& children = read->objects.at(read->objects.at(read->objects.root()).children[1]).children;
    REQUIRE(children.size() == 2);
    const auto* read_mine = std::get_if<Mine>(&read->objects.at(children[0]).kind);
    const auto* read_drum = std::get_if<OilDrum>(&read->objects.at(children[1]).kind);
    REQUIRE(read_mine != nullptr);
    REQUIRE(read_drum != nullptr);
    CHECK(read_mine->block == mine.block);
    CHECK(read_drum->block.set_off_by == 1);
    CHECK(read_drum->block.push_damage_limit == 50);
}

TEST_CASE("an arrow is read back under the launcher with its whole block", "[state stream]") {
    Builder builder;
    const ObjectId launcher = builder.state.objects.at(builder.root).children[1];
    Arrow arrow{};
    arrow.entity.block.layer = Layer::ARROWS;
    arrow.block.launch.team = 2;
    arrow.block.damage = 15;
    arrow.block.heading = 0x4000;
    arrow.block.sticking = 1;
    const ObjectId id = builder.state.objects.add(launcher, arrow);
    builder.state.world.entities.append(id);
    builder.state.world.layers[std::to_underlying(Layer::ARROWS)].append(id);
    StateLayout layout;
    const StateImage image = write_state(builder.state, &layout);
    CHECK(std::ranges::any_of(
        layout, [](const StateSpan& span) { return span.what == "arrow block" && span.object == "arrow of team 2"; }));
    const auto read = read_state(image, builder.state.settings);
    REQUIRE(read.has_value());
    CHECK(write_state(*read) == image);
    const auto& children = read->objects.at(read->objects.at(read->objects.root()).children[1]).children;
    REQUIRE(children.size() == 1);
    const auto* read_arrow = std::get_if<Arrow>(&read->objects.at(children[0]).kind);
    REQUIRE(read_arrow != nullptr);
    CHECK(read_arrow->block == arrow.block);
}

TEST_CASE("a gas cloud is read back under the launcher with its whole block", "[state stream]") {
    Builder builder;
    const ObjectId launcher = builder.state.objects.at(builder.root).children[1];
    GasCloud cloud{};
    cloud.block.strength = 5;
    cloud.block.team = 3;
    cloud.block.age = 0x4000;
    builder.state.objects.add(launcher, cloud);
    StateLayout layout;
    const StateImage image = write_state(builder.state, &layout);
    CHECK(std::ranges::any_of(layout, [](const StateSpan& span) {
        return span.what == "gas cloud block" && span.object == "gas cloud of team 3";
    }));
    const auto read = read_state(image, builder.state.settings);
    REQUIRE(read.has_value());
    CHECK(write_state(*read) == image);
    const auto& children = read->objects.at(read->objects.at(read->objects.root()).children[1]).children;
    REQUIRE(children.size() == 1);
    const auto* read_cloud = std::get_if<GasCloud>(&read->objects.at(children[0]).kind);
    REQUIRE(read_cloud != nullptr);
    CHECK(read_cloud->block == cloud.block);
}

TEST_CASE("a strike is read back under the launcher with its whole block", "[state stream]") {
    Builder builder;
    const ObjectId launcher = builder.state.objects.at(builder.root).children[1];
    AirStrike strike{};
    strike.block.launch.team = 4;
    strike.block.weapon.drops = 5;
    strike.block.weapon.drop_settings[3] = 9;
    builder.state.objects.add(launcher, strike);
    StateLayout layout;
    const StateImage image = write_state(builder.state, &layout);
    CHECK(std::ranges::any_of(layout, [](const StateSpan& span) {
        return span.what == "strike block" && span.object == "strike of team 4";
    }));
    const auto read = read_state(image, builder.state.settings);
    REQUIRE(read.has_value());
    CHECK(write_state(*read) == image);
    const auto& children = read->objects.at(read->objects.at(read->objects.root()).children[1]).children;
    REQUIRE(children.size() == 1);
    const auto* read_strike = std::get_if<AirStrike>(&read->objects.at(children[0]).kind);
    REQUIRE(read_strike != nullptr);
    CHECK(read_strike->block == strike.block);
}

TEST_CASE("a Dragon Ball is read back under the launcher with its whole block", "[state stream]") {
    Builder builder;
    const ObjectId launcher = builder.state.objects.at(builder.root).children[1];
    DragonBall ball{};
    ball.block.launch.team = 2;
    ball.block.strength = 50;
    builder.state.objects.add(launcher, ball);
    StateLayout layout;
    const StateImage image = write_state(builder.state, &layout);
    CHECK(std::ranges::any_of(layout, [](const StateSpan& span) {
        return span.what == "Dragon Ball block" && span.object == "Dragon Ball of team 2";
    }));
    const auto read = read_state(image, builder.state.settings);
    REQUIRE(read.has_value());
    CHECK(write_state(*read) == image);
    const auto& children = read->objects.at(read->objects.at(read->objects.root()).children[1]).children;
    REQUIRE(children.size() == 1);
    const auto* read_ball = std::get_if<DragonBall>(&read->objects.at(children[0]).kind);
    REQUIRE(read_ball != nullptr);
    CHECK(read_ball->block == ball.block);
}

TEST_CASE("a fire is read back under its listener with its whole block", "[state stream]") {
    Builder builder;
    const ObjectId launcher = builder.state.objects.at(builder.root).children[1];
    Fire fire{};
    fire.block.heat = 0x8000;
    fire.block.registry_slot = 3;
    fire.block.launch.team = 2;
    fire.block.launch.generations = 7;
    builder.state.objects.add(launcher, fire);
    StateLayout layout;
    const StateImage image = write_state(builder.state, &layout);
    CHECK(std::ranges::any_of(
        layout, [](const StateSpan& span) { return span.what == "fire block" && span.object == "fire of team 2"; }));
    const auto read = read_state(image, builder.state.settings);
    REQUIRE(read.has_value());
    CHECK(write_state(*read) == image);
    const auto& children = read->objects.at(read->objects.at(read->objects.root()).children[1]).children;
    REQUIRE(children.size() == 1);
    const auto* read_fire = std::get_if<Fire>(&read->objects.at(children[0]).kind);
    REQUIRE(read_fire != nullptr);
    CHECK(read_fire->block == fire.block);
}

TEST_CASE("an entity in no list is written as -1 and appended when read", "[state stream]") {
    Builder builder;
    builder.state.world.entities.empty_slot(builder.second_worm);
    builder.state.world.entities.compact();
    const StateImage image = write_state(builder.state);
    const auto read = read_state(image, builder.state.settings);
    REQUIRE(read.has_value());
    // The second worm is read before the gravestone, appended, and so takes
    // index 2, which the gravestone saved: like WA.exe's reload, the
    // gravestone then finds its slot taken and stays out of the list.
    const SlotList& entities = read->world.entities;
    REQUIRE(entities.size() == 3);
    CHECK(std::holds_alternative<Worm>(read->objects.at(entities[2]).kind));
    CHECK(read->world.layers[13].size() == 1);
    CHECK_FALSE(entities.index_of(read->world.layers[13][0]).has_value());
}

TEST_CASE("a removed object's emptied slot is passed over", "[state stream]") {
    Builder builder;
    const StateImage full = write_state(builder.state);
    const ObjectId decor_owner = builder.state.objects.at(builder.root).children[5];
    const ObjectId first_decor = builder.state.objects.at(decor_owner).children[0];
    builder.state.objects.remove(first_decor);
    const StateImage image = write_state(builder.state);
    // One decor sprite fewer: its header, terminator, data marker, tag and block.
    CHECK(image.hashed.size() < full.hashed.size());
    const auto read = read_state(image, builder.state.settings);
    REQUIRE(read.has_value());
    CHECK(write_state(*read) == image);
}

TEST_CASE("before logic version 497 the frame-time scale is not in the stream", "[state stream]") {
    Builder builder;
    const std::size_t with_scale = write_state(builder.state).hashed.size();
    builder.state.settings.logic_version = FRAME_TIME_SCALE_VERSION - 1;
    const StateImage image = write_state(builder.state);
    CHECK(image.hashed.size() == with_scale - 4);
    const auto read = read_state(image, builder.state.settings);
    REQUIRE(read.has_value());
    CHECK(read->frame_time_scale == 0);
    CHECK(write_state(*read) == image);
}

TEST_CASE("logic versions before the supported layout are refused", "[state stream]") {
    const Builder builder;
    const StateImage image = write_state(builder.state);
    Settings old = builder.state.settings;
    old.logic_version = FIRST_STREAM_VERSION - 1;
    CHECK(error_of(image, old).error == StateError::UNSUPPORTED_VERSION);
}

TEST_CASE("the oldest supported logic version reads back its own stream", "[state stream]") {
    Builder builder;
    builder.state.settings.logic_version = FIRST_STREAM_VERSION;
    builder.state.data.handles.capacity = static_cast<std::uint32_t>(SMALL_REGISTRY_SLOTS);
    const StateImage image = write_state(builder.state);
    const auto read = read_state(image, builder.state.settings);
    REQUIRE(read.has_value());
    CHECK(write_state(*read) == image);
}

namespace {

// Two of the stream's dwords, in bytes.
constexpr std::size_t TWO_DWORDS = 2 * sizeof(std::uint32_t);

// The hashed sizes of the builder's state at a logic version and the one
// before it, and the older state read back from its own stream.
struct VersionStep {
    std::size_t newer = 0;
    std::size_t older = 0;
};

// The registry's size the match data starts with at a logic
// version.
std::uint32_t registry_slots(std::int32_t logic_version) {
    return static_cast<std::uint32_t>(Rules{logic_version}.big_handle_registry() ? HANDLE_SLOTS : SMALL_REGISTRY_SLOTS);
}

VersionStep step_at(Builder& builder, std::int32_t from) {
    builder.state.settings.logic_version = from;
    builder.state.data.handles.capacity = registry_slots(from);
    const std::size_t newer = write_state(builder.state).hashed.size();
    builder.state.settings.logic_version = from - 1;
    builder.state.data.handles.capacity = registry_slots(from - 1);
    const StateImage image = write_state(builder.state);
    const auto read = read_state(image, builder.state.settings);
    REQUIRE(read.has_value());
    CHECK(write_state(*read) == image);
    return {.newer = newer, .older = image.hashed.size()};
}

}  // namespace

TEST_CASE("before logic version 392 a worm leaves its last dword out", "[state stream]") {
    Builder builder;
    const VersionStep step = step_at(builder, WHOLE_WORM_BLOCK_VERSION);
    CHECK(step.older == step.newer - TWO_DWORDS);
}

TEST_CASE("before logic version 301 the weapon-drop flags are not in the stream", "[state stream]") {
    Builder builder;
    const VersionStep step = step_at(builder, WEAPON_DROP_FLAGS_VERSION);
    CHECK(step.older == step.newer - 0x18);
}

TEST_CASE("before logic version 101 the random and manager blocks leave a dword out", "[state stream]") {
    Builder builder;
    builder.state.data.random.match_random = 0x01020304;
    const VersionStep step = step_at(builder, OLD_LAYOUTS_VERSION);
    CHECK(step.older == step.newer - TWO_DWORDS);
    // The fields around the left-out dwords still come back.
    const StateImage image = write_state(builder.state);
    const auto read = read_state(image, builder.state.settings);
    REQUIRE(read.has_value());
    CHECK(read->data.random.match_random == 0x01020304u);
    CHECK(std::get<Manager>(read->objects.at(read->objects.root()).kind).frame.quake == wh::math::Fixed::from_raw(17));
}

TEST_CASE("before logic version 93 a worm leaves its last two dwords out", "[state stream]") {
    Builder builder;
    const VersionStep step = step_at(builder, 93);
    CHECK(step.older == step.newer - TWO_DWORDS);
    const auto read = read_state(write_state(builder.state), builder.state.settings);
    REQUIRE(read.has_value());
    const ObjectId team = read->objects.at(read->objects.root()).children[2];
    CHECK(std::get<Worm>(read->objects.at(read->objects.at(team).children[0]).kind).block.slot == 1u);
}

TEST_CASE("before logic version 80 a crate writes its old contents only", "[state stream]") {
    Builder builder;
    const ObjectId drops = builder.state.objects.at(builder.root).children[1];
    Crate crate{};
    crate.entity.block.layer = Layer::CRATES;
    crate.block.handle_slot = 4;
    crate.block.blown_up_by = 2;
    const ObjectId id = builder.state.objects.add(drops, crate);
    builder.state.world.entities.append(id);
    builder.state.world.layers[11].append(id);
    const VersionStep step = step_at(builder, 80);
    CHECK(step.older == step.newer - (sizeof(CrateBlock) - 0x16C));
    const auto read = read_state(write_state(builder.state), builder.state.settings);
    REQUIRE(read.has_value());
    const ObjectId listener = read->objects.at(read->objects.root()).children[1];
    const auto& box = std::get<Crate>(read->objects.at(read->objects.at(listener).children[0]).kind);
    CHECK(box.block.handle_slot == 4);
    CHECK(box.block.blown_up_by == 2);
}

// Before logic version 30 a worm's block is 0x14 bytes shorter:
// the two worms of step_at's match leave that much more out.
constexpr std::size_t TWO_WORMS_BEFORE_30 = std::size_t{2} * (std::size_t{0x23C} - std::size_t{0x228});

TEST_CASE("before logic versions 52 and 30 a worm leaves more of its block out", "[state stream]") {
    Builder builder;
    const VersionStep at_52 = step_at(builder, 52);
    CHECK(at_52.older == at_52.newer - TWO_DWORDS);
    const VersionStep at_30 = step_at(builder, 30);
    CHECK(at_30.older == at_30.newer - TWO_WORMS_BEFORE_30);
}

TEST_CASE("before logic version 30 a projectile leaves its last two dwords out", "[state stream]") {
    Builder builder;
    const ObjectId drops = builder.state.objects.at(builder.root).children[1];
    Projectile projectile{};
    projectile.entity.block.layer = Layer::PROJECTILES;
    projectile.block.launch.team = 1;
    projectile.block.fuse_left_ms = 2980;
    const ObjectId id = builder.state.objects.add(drops, projectile);
    builder.state.world.entities.append(id);
    builder.state.world.layers[15].append(id);
    // The projectile's two dwords, and the worms' (before logic version 30 a
    // worm leaves 0x14 bytes more out).
    const VersionStep step = step_at(builder, 30);
    CHECK(step.older == step.newer - (2 * sizeof(std::uint32_t)) - TWO_WORMS_BEFORE_30);
}

TEST_CASE("before logic version 41 a crate leaves out the team that set it off", "[state stream]") {
    Builder builder;
    const ObjectId drops = builder.state.objects.at(builder.root).children[1];
    Crate crate{};
    crate.entity.block.layer = Layer::CRATES;
    crate.block.handle_slot = 4;
    const ObjectId id = builder.state.objects.add(drops, crate);
    builder.state.world.entities.append(id);
    builder.state.world.layers[11].append(id);
    const VersionStep step = step_at(builder, 41);
    CHECK(step.older == step.newer - sizeof(std::uint32_t));
}

TEST_CASE("before logic versions 41 and 30 mines and oil drums leave their last dword out", "[state stream]") {
    Builder builder;
    const ObjectId launcher = builder.state.objects.at(builder.root).children[1];
    Mine mine{};
    mine.entity.block.layer = Layer::MINES;
    mine.block.check_phase = 0x1234;
    OilDrum drum{};
    drum.entity.block.layer = Layer::OIL_DRUMS;
    drum.block.push_damage_limit = 50;
    const ObjectId mine_id = builder.state.objects.add(launcher, mine);
    const ObjectId drum_id = builder.state.objects.add(launcher, drum);
    for (const auto& [id, layer] : {std::pair{mine_id, 10U}, std::pair{drum_id, 17U}}) {
        builder.state.world.entities.append(id);
        builder.state.world.layers[layer].append(id);
    }

    const VersionStep at_41 = step_at(builder, 41);
    CHECK(at_41.older == at_41.newer - sizeof(std::uint32_t));
    // The mine's dword, and the worms' (before logic version 30 a worm leaves 0x14 bytes more out).
    const VersionStep at_30 = step_at(builder, 30);
    CHECK(at_30.older == at_30.newer - sizeof(std::uint32_t) - TWO_WORMS_BEFORE_30);
}

TEST_CASE("before logic version 60 the entity-handle registry keeps 256 slots", "[state stream]") {
    Builder builder;
    const VersionStep step = step_at(builder, BIG_REGISTRY_VERSION);
    CHECK(step.older == step.newer - 3 * (HANDLE_SLOTS - SMALL_REGISTRY_SLOTS) * sizeof(std::uint32_t));
    const StateImage image = write_state(builder.state);
    const auto read = read_state(image, builder.state.settings);
    REQUIRE(read.has_value());
    CHECK(read->data.handles.capacity == SMALL_REGISTRY_SLOTS);
    CHECK(read->data.handles.free_slots[0] == 7u);
    CHECK(write_state(*read) == image);
}

TEST_CASE("before logic version 77 a team writes its first 0x50 bytes", "[state stream]") {
    Builder builder;
    const VersionStep step = step_at(builder, 77);
    CHECK(step.older == step.newer - (sizeof(TeamBlock) - 0x50));
}

TEST_CASE("a record that ends early is truncated", "[state stream]") {
    const Builder builder;
    const Settings& settings = builder.state.settings;
    const StateImage image = write_state(builder.state);

    // Cut in the registry, in the middle of the objects, and just before the end.
    for (const std::size_t keep : {std::size_t{0x100}, image.hashed.size() - 0x300, image.hashed.size() - 1}) {
        StateImage cut = image;
        cut.hashed.resize(keep);
        CHECK(error_of(cut, settings).error == StateError::TRUNCATED);
    }

    StateImage cut = image;
    cut.unhashed.resize(cut.unhashed.size() - 4);
    CHECK(error_of(cut, settings).error == StateError::TRUNCATED);
}

TEST_CASE("bytes after the data are refused", "[state stream]") {
    const Builder builder;
    const StateImage image = write_state(builder.state);
    StateImage longer = image;
    longer.hashed.push_back(0);
    CHECK(error_of(longer, builder.state.settings).error == StateError::TRAILING_BYTES);
    longer = image;
    longer.unhashed.push_back(0);
    CHECK(error_of(longer, builder.state.settings).error == StateError::TRAILING_BYTES);
}

TEST_CASE("a fixed byte with another value is a bad marker", "[state stream]") {
    const Builder builder;
    const StateImage image = write_state(builder.state);
    const std::size_t marker = 0x38 + std::size_t{3} * 4 * HANDLE_SLOTS + 8 + 0x101C + 0x2C10 + 0x18;
    StateImage bad = image;
    bad.hashed[marker] = '?';
    CHECK(error_of(bad, builder.state.settings).error == StateError::BAD_MARKER);
    // The manager's own kind tag after the world block.
    bad = image;
    bad.hashed[marker + 4 + 0xC] = 5;
    CHECK(error_of(bad, builder.state.settings).error == StateError::BAD_MARKER);
    // The 1 between the manager's two copies of its tag.
    bad = image;
    bad.hashed[marker + 4 + 0xC + 1] = 7;
    CHECK(error_of(bad, builder.state.settings).error == StateError::BAD_MARKER);
}

TEST_CASE("an object of a kind wh-sim does not have yet is refused", "[state stream]") {
    const Builder builder;
    const StateImage image = write_state(builder.state);
    // The manager's first child, the landscape entity, comes right after the
    // manager's five header bytes.
    const std::size_t marker = 0x38 + std::size_t{3} * 4 * HANDLE_SLOTS + 8 + 0x101C + 0x2C10 + 0x18;
    StateImage bad = image;
    const std::size_t first_child = marker + 4 + 0xC + 5;
    REQUIRE(bad.hashed[first_child] == std::to_underlying(LandscapeEntity::KIND_TAG));
    bad.hashed[first_child] = 99;
    const StateLoadError error = error_of(bad, builder.state.settings);
    CHECK(error.error == StateError::UNSUPPORTED_KIND);
    CHECK(error.kind_tag == static_cast<KindTag>(99));  // no kind's tag
}

TEST_CASE("an entity's layer and saved indices are checked", "[state stream]") {
    const Builder builder;
    const StateImage image = write_state(builder.state);
    const std::size_t block = marked_entity_block(image);
    StateImage bad = image;
    write_dword(bad.hashed, block, 40);  // its layer
    CHECK(error_of(bad, builder.state.settings).error == StateError::BAD_LAYER);
    bad = image;
    write_dword(bad.hashed, block + 0xA8, 0x10000);  // its index in its layer
    CHECK(error_of(bad, builder.state.settings).error == StateError::BAD_INDEX);
}

TEST_CASE("a planned arc longer than WA.exe keeps is refused", "[state stream]") {
    for (const std::int32_t steps : {65, -1}) {
        Builder builder;
        Worm& worm = builder.worm_at(builder.first_worm);
        worm.entity.block.projectile_physics = 1;
        const StateImage image = write_state(builder.state);
        StateImage bad = image;
        write_dword(bad.hashed, marked_entity_block(image) + 0xD0 - 0x30, steps);
        CHECK(error_of(bad, builder.state.settings).error == StateError::BAD_ARC);
    }
}

TEST_CASE("objects nested deeper than WA.exe ever does are refused", "[state stream]") {
    Builder builder;
    ObjectId owner = builder.root;

    for (int depth = 0; depth < 9; ++depth) {
        owner = builder.state.objects.add(owner, Builder::listener(0x19));
    }

    const StateImage image = write_state(builder.state);
    CHECK(error_of(image, builder.state.settings).error == StateError::TOO_DEEP);
}

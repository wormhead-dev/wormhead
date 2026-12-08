// SPDX-License-Identifier: GPL-3.0-or-later
// A worm's own entity slots (worm_physics.cc): how it takes another
// entity's hit, lands, takes fall damage and bounces, how its arc rebounds,
// and what a push, the water and a gap in its arc do to it.
#include <world/entities.hh>
#include <worms/worm.hh>
#include <worms/worm_physics.hh>
#include <worms/worm_sound.hh>

#include <wh/math/random.hh>
#include <wh/sim/events/effects_thrown.hh>
#include <wh/sim/events/sound.hh>

#include <support/test_match.hh>

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <tuple>
#include <utility>
#include <variant>
#include <vector>

using namespace wh::sim;
using testing::TestMatch;
using wh::math::Fixed;

namespace {

constexpr std::uint32_t PIXEL_SHAPE = 3;

// The physics moved worm (1, 1) into `other` from `direction`.
bool confirm(TestMatch& match, ObjectId other, HitSide direction) {
    Worm& worm = match.worm(1, 1);
    bool result = false;
    match.call(match.worm_id(1, 1),
               [&](auto&, MatchDelivery& delivery) { result = worm_confirm_hit(worm, other, direction, delivery); });
    return result;
}

// Slot 7: `moving` ran into worm (1, 1) from `direction`.
std::int32_t respond(TestMatch& match, ObjectId moving, HitSide direction) {
    Worm& worm = match.worm(1, 1);
    std::int32_t result = 0;
    match.call(match.worm_id(1, 1), [&](auto&, MatchDelivery& delivery) {
        result = worm_respond_to_hit(worm, moving, direction, delivery);
    });
    return result;
}

// Worm (1, 1)'s arc ran into `other`.
void arc_hit(TestMatch& match, ObjectId other) {
    Worm& worm = match.worm(1, 1);
    match.call(match.worm_id(1, 1), [&](auto&, MatchDelivery& delivery) { worm_arc_hit(worm, other, delivery); });
}

// A landscape `width` by `height` pixels, empty until filled; every worm
// becomes a single pixel that collides with it and nothing else.
void make_landscape(TestMatch& match, std::int32_t width, std::int32_t height) {
    CollisionMask& mask = match.state.landscape.mask;
    mask.width = width;
    mask.height = height;
    mask.stride = static_cast<std::size_t>((width + 31) / 32) * 4;
    mask.rows.assign(mask.stride * static_cast<std::size_t>(height), 0);
    CollisionShape landscape;
    landscape.landscape = true;
    match.state.setup.shapes[LANDSCAPE_SHAPE] = landscape;
    CollisionShape pixel;
    pixel.mask = {.width = 1, .height = 1, .stride = 4, .rows = {1, 0, 0, 0}};
    match.state.setup.shapes[PIXEL_SHAPE] = pixel;
    match.state.objects.get<LandscapeEntity>(match.landscape).entity.block.targetable = 1;

    for (const auto& team : match.worms) {
        for (const ObjectId id : team) {
            EntityBlock& entity = match.state.objects.get<Worm>(id).entity.block;
            entity.shape = PIXEL_SHAPE;
            entity.collides_with = layer_bit(Layer::LANDSCAPE);
        }
    }
}

// Worm (1, 1) at (130, 500) stands on solid ground: the row under it down
// to the landscape's bottom.
TestMatch on_ground() {
    TestMatch match({1});
    make_landscape(match, 256, 600);
    CollisionMask& mask = match.state.landscape.mask;
    std::fill(mask.rows.begin() + static_cast<std::ptrdiff_t>(501 * mask.stride), mask.rows.end(), std::uint8_t{0xFF});
    return match;
}

}  // namespace

// --- Hits the worm takes ---

TEST_CASE("a swimming worm, or a hit from something that is not an entity, is not hit", "[worm physics]") {
    TestMatch match({2});
    Worm& worm = match.worm(1, 1);
    Worm& mover = match.worm(1, 2);
    mover.entity.block.layer = Layer::JUMPING_WORMS;
    mover.entity.block.y = Fixed::from_int(510);
    worm.entity.block.state = std::to_underlying(WormState::SWIMMING);
    CHECK(respond(match, match.worm_id(1, 2), HitSide::DOWN) == 0);
    CHECK(state_of(worm) == WormState::SWIMMING);

    worm.entity.block.state = std::to_underlying(WormState::IDLE);
    CHECK(respond(match, match.root, HitSide::DOWN) == 0);
    CHECK(state_of(worm) == WormState::IDLE);
}

TEST_CASE("a worm jumping into another from more than 8 pixels below, steeply, knocks it flying", "[worm physics]") {
    const auto hit = [](std::int32_t dx, std::int32_t dy) {
        TestMatch match({2});
        Worm& worm = match.worm(1, 1);
        Worm& jumper = match.worm(1, 2);
        jumper.entity.block.layer = Layer::JUMPING_WORMS;
        jumper.entity.block.x = worm.entity.block.x + Fixed::from_int(dx);
        jumper.entity.block.y = worm.entity.block.y + Fixed::from_int(dy);
        jumper.entity.block.speed_y = Fixed::from_int(-3);
        worm.entity.block.speed_x = Fixed::from_int(2);
        const std::int32_t result = respond(match, match.worm_id(1, 2), HitSide::DOWN);
        const bool flung = state_of(worm) == WormState::FLYING;
        if (flung) {
            // It takes the jumper's rise and loses its sideways speed.
            CHECK(worm.entity.block.speed_y == Fixed::from_int(-3));
            CHECK(worm.entity.block.speed_x == Fixed());
            CHECK(result == 1);
        } else {
            CHECK(result == 0);
        }

        return flung;
    };
    CHECK(hit(1, 10));
    CHECK(hit(-5, 10));
    // Not far enough below, or not steeply enough.
    CHECK_FALSE(hit(1, 8));
    CHECK_FALSE(hit(10, 10));
}

TEST_CASE("a worm sliding into another pushes it along and gives it its state", "[worm physics]") {
    TestMatch match({2});
    Worm& worm = match.worm(1, 1);
    Worm& slider = match.worm(1, 2);
    slider.entity.block.layer = Layer::MOVING_WORMS;
    slider.entity.block.state = std::to_underlying(WormState::FLYING);
    slider.entity.block.speed_x = Fixed::from_int(2);
    CHECK(respond(match, match.worm_id(1, 2), HitSide::RIGHT) == 1);
    CHECK(worm.entity.block.speed_x == Fixed::from_int(2));
    CHECK(state_of(worm) == WormState::FLYING);
    // The knock's voice.
    CHECK(match.state.data.random.match_random == wh::math::MatchRandom(0).next(0));

    // Already in the slider's state, it keeps it.
    worm.entity.block.speed_x = Fixed();
    CHECK(respond(match, match.worm_id(1, 2), HitSide::RIGHT) == 1);
    CHECK(worm.entity.block.speed_x == Fixed::from_int(2));
    CHECK(state_of(worm) == WormState::FLYING);
}

TEST_CASE("the turn's worm knocked off its feet pushes others by the scheme's share", "[worm physics]") {
    const auto push_of = [](std::int32_t version, std::uint32_t knocked_flag, std::uint32_t active_worm) {
        TestMatch match({2});
        match.state.settings.logic_version = version;
        match.state.settings.worm_push_percent = 50;
        match.state.data.teams.teams[0].active_worm = active_worm;
        Worm& slider = match.worm(1, 2);
        slider.entity.block.layer = Layer::MOVING_WORMS;
        slider.entity.block.state = std::to_underlying(WormState::SLIDING);
        slider.entity.block.speed_x = Fixed::from_int(2);
        slider.block.knocked_into_flight = knocked_flag;
        respond(match, match.worm_id(1, 2), HitSide::RIGHT);
        return match.worm(1, 1).entity.block.speed_x;
    };
    CHECK(push_of(400, 1, 2) == Fixed::from_int(1));
    // Not knocked, not the team's worm in play, or before logic version -2:
    // the whole push.
    CHECK(push_of(400, 0, 2) == Fixed::from_int(2));
    CHECK(push_of(400, 1, 1) == Fixed::from_int(2));
    CHECK(push_of(-3, 1, 2) == Fixed::from_int(2));
}

TEST_CASE("a worm pushed during its turn slides, or falls before logic version 21", "[worm physics]") {
    const auto state_of_pushed = [](std::int32_t version) {
        TestMatch match({2});
        match.state.settings.logic_version = version;
        match.worm(1, 1).block.has_turn = 1;
        Worm& slider = match.worm(1, 2);
        slider.entity.block.layer = Layer::MOVING_WORMS;
        slider.entity.block.state = std::to_underlying(WormState::FLYING);
        respond(match, match.worm_id(1, 2), HitSide::RIGHT);
        return state_of(match.worm(1, 1));
    };
    CHECK(state_of_pushed(400) == WormState::SLIDING);
    CHECK(state_of_pushed(20) == WormState::FALLING);
    // Before logic version -1 the turn makes no difference.
    CHECK(state_of_pushed(-2) == WormState::FLYING);
}

TEST_CASE("an entity that is not a worm pushes a worm by its whole speed", "[worm physics]") {
    TestMatch match({1});
    Gravestone stone{};
    stone.entity.block.layer = Layer::MOVING_WORMS;
    stone.entity.block.state = std::to_underlying(WormState::TUMBLING_NEW);
    stone.entity.block.speed_x = Fixed::from_int(-3);
    const ObjectId id = match.state.objects.add(match.teams[0], stone);
    CHECK(respond(match, id, HitSide::RIGHT) == 1);
    CHECK(match.worm(1, 1).entity.block.speed_x == Fixed::from_int(-3));
    CHECK(state_of(match.worm(1, 1)) == WormState::TUMBLING_NEW);
}

TEST_CASE("a worm in the air trades momentum with what hits it; a standing one ignores it", "[worm physics]") {
    for (const WormState state : {WormState::JUMPING, WormState::FALLING, WormState::SLIDING, WormState::FLYING,
                                  WormState::TUMBLING, WormState::TUMBLING_NEW}) {
        TestMatch match({2});
        Worm& worm = match.worm(1, 1);
        worm.entity.block.state = std::to_underlying(state);
        worm.entity.block.speed_y = Fixed::from_int(1);
        Worm& other = match.worm(1, 2);
        other.entity.block.speed_y = Fixed::from_int(2);
        CHECK(respond(match, match.worm_id(1, 2), HitSide::DOWN) == 1);
        // Half the difference in momentum moves across.
        CHECK(worm.entity.block.speed_y == Fixed::from_raw(0x18000));
        CHECK(other.entity.block.speed_y == Fixed::from_raw(0x18000));
    }

    TestMatch match({2});
    match.worm(1, 2).entity.block.speed_y = Fixed::from_int(2);
    CHECK(respond(match, match.worm_id(1, 2), HitSide::DOWN) == 0);
    CHECK(match.worm(1, 1).entity.block.speed_y == Fixed());
    // A moving worm that is not knocked off its feet does not push either.
    Worm& faller = match.worm(1, 2);
    faller.entity.block.layer = Layer::MOVING_WORMS;
    faller.entity.block.state = std::to_underlying(WormState::DROWNING);
    CHECK(respond(match, match.worm_id(1, 2), HitSide::DOWN) == 0);
    CHECK(state_of(match.worm(1, 1)) == WormState::IDLE);
}

// --- Hits the worm makes ---

TEST_CASE("a swimming worm bounces off what it meets like any entity", "[worm physics]") {
    TestMatch match({1});
    Worm& worm = match.worm(1, 1);
    EntityBlock& entity = worm.entity.block;
    entity.state = std::to_underlying(WormState::SWIMMING);
    entity.speed_x = Fixed::from_int(1);
    entity.speed_y = Fixed::from_int(2);
    entity.friction = Fixed::from_raw(0x8000);
    entity.bounce_y = Fixed::from_raw(0x8000);
    worm.block.rope_used = 5;
    CHECK(confirm(match, match.landscape, HitSide::DOWN));
    CHECK(entity.speed_x == Fixed::from_raw(0x8000));
    CHECK(entity.speed_y == Fixed::from_int(-1));
    // None of the landing's bookkeeping.
    CHECK(worm.block.rope_used == 5);
}

TEST_CASE("under the scheme's bounce a worm bounces off what it hits by the bounce", "[worm physics]") {
    TestMatch match({1});
    match.state.settings.bounce = 0x8000;
    Worm& worm = match.worm(1, 1);
    EntityBlock& entity = worm.entity.block;
    entity.state = std::to_underlying(WormState::FALLING);
    entity.speed_y = Fixed::from_int(2);
    CHECK(confirm(match, match.landscape, HitSide::DOWN));
    CHECK(entity.speed_y == Fixed::from_int(-1));
    CHECK(entity.bounce_x == Fixed::from_raw(0x8000));
    CHECK(entity.bounce_y == Fixed::from_raw(0x8000));
    CHECK(state_of(worm) == WormState::FALLING);
}

TEST_CASE("under the scheme's bounce a jumping worm lands as without it", "[worm physics]") {
    for (const WormState state :
         {WormState::JUMPING, WormState::PARACHUTE, WormState::PNEUMATIC_DRILL, WormState::FIRE_PUNCH}) {
        for (const bool floor_shift : {false, true}) {
            INFO(std::to_underlying(state) << " " << floor_shift);
            TestMatch plain({1});
            TestMatch bouncy({1});
            bouncy.state.settings.bounce = 0x8000;

            for (TestMatch* match : {&plain, &bouncy}) {
                match->state.settings.early_emulation = floor_shift;
                EntityBlock& entity = match->worm(1, 1).entity.block;
                entity.state = std::to_underlying(state);
                entity.speed_x = Fixed::from_int(1);
                entity.speed_y = Fixed::from_int(2);
                entity.bounce_x = Fixed::from_raw(0x9999);
                entity.bounce_y = {};
            }

            const bool landed = confirm(plain, plain.landscape, HitSide::DOWN);
            // Without the floor shift the worm always takes the hit.
            CHECK(confirm(bouncy, bouncy.landscape, HitSide::DOWN) == (landed || !floor_shift));
            const EntityBlock& entity = bouncy.worm(1, 1).entity.block;
            CHECK(entity.speed_x == plain.worm(1, 1).entity.block.speed_x);
            CHECK(entity.speed_y == plain.worm(1, 1).entity.block.speed_y);
            CHECK(entity.state == plain.worm(1, 1).entity.block.state);
            CHECK(entity.bounce_x == Fixed::from_raw(0x8000));
            CHECK(entity.bounce_y == Fixed::from_raw(0x8000));
        }
    }
}

TEST_CASE("from emulation bucket 35 a jumping worm under the bounce answers as the landing does", "[worm physics]") {
    TestMatch plain({1});
    TestMatch bouncy({1});
    bouncy.state.settings.bounce = 0x8000;

    for (TestMatch* match : {&plain, &bouncy}) {
        match->state.settings.emulation_bucket = 35;
        match->worm(1, 1).entity.block.state = std::to_underlying(WormState::JUMPING);
        match->worm(1, 1).entity.block.speed_y = Fixed::from_int(2);
    }

    CHECK(confirm(bouncy, bouncy.landscape, HitSide::DOWN) == confirm(plain, plain.landscape, HitSide::DOWN));
}

namespace {

constexpr std::uint16_t FIRST_KEY = 17;   // worm (1, 1): 16 * team + slot
constexpr std::uint16_t SECOND_KEY = 18;  // worm (1, 2)

// Worm (1, 1) under the scheme's bounce runs into worm (1, 2) at `frame`;
// the bounce turns the tracked pairs on.
struct BouncingWorms : TestMatch {
    BouncingWorms() : TestMatch({2}) {
        state.settings.bounce = 0x8000;
        state.tracked = std::array<TrackedPair, TRACKED_PAIR_COUNT>{};
        worm(1, 1).entity.block.state = std::to_underlying(WormState::FALLING);
    }

    bool hit(std::uint32_t frame, HitSide direction) {
        state.data.frame.frame = frame;
        return confirm(*this, worm_id(1, 2), direction);
    }

    [[nodiscard]] const TrackedPair& pair(std::size_t index) const { return state.tracked.value().at(index); }

    TrackedPair& pair(std::size_t index) { return state.tracked.value().at(index); }
};

bool same(const TrackedPair& pair, std::uint16_t first, std::uint16_t second, std::uint32_t value) {
    return pair.first_worm == first && pair.second_worm == second && pair.value == value;
}

}  // namespace

TEST_CASE("under the scheme's bounce two worms that meet are tracked", "[worm physics]") {
    BouncingWorms match;
    match.hit(100, HitSide::DOWN);
    CHECK(same(match.pair(0), FIRST_KEY, SECOND_KEY, 100));
    CHECK(same(match.pair(1), 0, 0, 0));
}

TEST_CASE("two worms that meet again the next frame are moved a pixel apart", "[worm physics]") {
    SECTION("vertically, along the speed") {
        for (const auto& [speed, step] : {std::pair{2, 1}, std::pair{-2, -1}, std::pair{0, -1}}) {
            BouncingWorms match;
            match.hit(100, HitSide::DOWN);
            EntityBlock& entity = match.worm(1, 1).entity.block;
            entity.speed_y = Fixed::from_int(speed);
            const Fixed y = entity.y;
            const Fixed x = entity.x;
            CHECK(match.hit(101, HitSide::DOWN));
            CHECK(entity.y == y + Fixed::from_int(step));
            CHECK(entity.x == x);
            CHECK(entity.speed_y == Fixed::from_int(speed));
        }
    }

    SECTION("sideways from the right, or the left from emulation bucket 35") {
        for (const auto& [direction, mode] : {std::pair{HitSide::LEFT, 0}, std::pair{HitSide::RIGHT, 35}}) {
            BouncingWorms match;
            match.state.settings.emulation_bucket = static_cast<std::int8_t>(mode);
            match.hit(100, direction);
            EntityBlock& entity = match.worm(1, 1).entity.block;
            entity.speed_x = Fixed::from_int(-1);
            const Fixed x = entity.x;
            CHECK(match.hit(101, direction));
            CHECK(entity.x == x - Fixed::from_int(1));
        }
    }

    SECTION("from the left before emulation bucket 35, vertically") {
        BouncingWorms match;
        match.hit(100, HitSide::RIGHT);
        EntityBlock& entity = match.worm(1, 1).entity.block;
        entity.speed_y = Fixed::from_int(1);
        const Fixed y = entity.y;
        CHECK(match.hit(101, HitSide::RIGHT));
        CHECK(entity.y == y + Fixed::from_int(1));
    }
}

TEST_CASE("a pair older than the frame before is replaced; one from it is kept", "[worm physics]") {
    BouncingWorms match;
    match.hit(100, HitSide::DOWN);
    // Two frames on, the first pair is free again.
    match.hit(102, HitSide::DOWN);
    CHECK(match.pair(0).value == 102);
    CHECK(match.pair(1).value == 0);
    // A different pair the frame after takes the next slot.
    match.pair(0).second_worm = FIRST_KEY;
    match.hit(103, HitSide::DOWN);
    CHECK(match.pair(0).value == 102);
    CHECK(same(match.pair(1), FIRST_KEY, SECOND_KEY, 103));
}

TEST_CASE("with the floor shift a pair from any side but the right forgets its worm", "[worm physics]") {
    for (const auto& [direction, kept] : {std::pair{HitSide::DOWN, false}, std::pair{HitSide::LEFT, true}}) {
        BouncingWorms match;
        match.state.settings.early_emulation = true;
        match.hit(100, direction);
        CHECK(match.pair(0).first_worm == (kept ? FIRST_KEY : 0));
        CHECK(match.pair(0).value == 100);
    }
}

TEST_CASE("the tracked pairs looked at are 20, all 50 from emulation bucket 35 and logic version 59",
          "[worm physics]") {
    for (const auto& [mode, logic, pairs] :
         {std::tuple{0, 500, 20U}, std::tuple{35, 500, 50U}, std::tuple{35, 58, 20U}}) {
        INFO(mode << " " << logic);
        BouncingWorms match;
        match.state.settings.emulation_bucket = static_cast<std::int8_t>(mode);
        match.state.settings.logic_version = logic;

        for (std::size_t index = 0; index < pairs; ++index) {
            match.pair(index).value = 100;
        }

        match.worm(1, 1).entity.block.speed_y = Fixed::from_int(4);
        // With every pair looked at taken nothing is tracked, and the worm
        // thuds and bounces as with a free pair.
        CHECK(match.hit(100, HitSide::DOWN));

        for (std::size_t index = 0; index < pairs; ++index) {
            CHECK(same(match.pair(index), 0, 0, 100));
        }

        if (pairs < TRACKED_PAIR_COUNT) {
            CHECK(same(match.pair(pairs), 0, 0, 0));
        }

        CHECK(match.state.unported.parts.empty());
        CHECK(match.events.told<SoundStarted>().size() == 1);
        CHECK(match.worm(1, 1).entity.block.speed_y.raw() < 0);
    }

    BouncingWorms roomy;
    roomy.state.settings.emulation_bucket = 35;
    roomy.state.settings.logic_version = 500;

    for (std::size_t index = 0; index < 20; ++index) {
        roomy.pair(index).value = 100;
    }

    roomy.hit(100, HitSide::DOWN);
    CHECK(same(roomy.pair(20), FIRST_KEY, SECOND_KEY, 100));
}

TEST_CASE("in emulation buckets 2..34, or against the landscape, nothing is tracked", "[worm physics]") {
    for (const std::int8_t mode : {std::int8_t{2}, std::int8_t{34}}) {
        BouncingWorms match;
        match.state.settings.emulation_bucket = mode;
        match.hit(100, HitSide::DOWN);
        CHECK(match.pair(0).value == 0);
    }

    BouncingWorms match;
    match.state.data.frame.frame = 100;
    confirm(match, match.landscape, HitSide::DOWN);
    CHECK(match.pair(0).value == 0);
}

TEST_CASE("a worm finds no crate or mine in its way to pick up yet", "[worm physics]") {
    for (const Layer layer : {Layer::CRATES, Layer::UNKNOWN_12}) {
        for (const std::uint32_t pending : {0u, 1u}) {
            TestMatch match({2});
            Worm& worm = match.worm(1, 1);
            worm.entity.block.state = std::to_underlying(WormState::FALLING);
            worm.block.pickup_scan_pending = pending;
            match.worm(1, 2).entity.block.layer = layer;
            // The scan finds nothing, so the worm lands on it.
            CHECK(confirm(match, match.worm_id(1, 2), HitSide::DOWN));
            CHECK(state_of(worm) == WormState::LANDING);
        }
    }
}

TEST_CASE("a knocked worm that hits a wall is flying, remembers it, and slides", "[worm physics]") {
    TestMatch match({1});
    Worm& worm = match.worm(1, 1);
    EntityBlock& entity = worm.entity.block;
    entity.state = std::to_underlying(WormState::KNOCKED);
    entity.speed_x = Fixed::from_int(2);
    entity.speed_y = Fixed::from_raw(0x8000);
    worm.block.rope_used = 5;
    worm.block.ropes_left = 6;
    worm.block.rope_flying = 7;
    CHECK(confirm(match, match.landscape, HitSide::RIGHT));
    CHECK(worm.block.knocked_into_flight == 1u);
    CHECK(worm.block.rope_used == 0);
    CHECK(worm.block.ropes_left == 0);
    CHECK(worm.block.rope_flying == 0);
    CHECK(worm.block.max_impact_x == 0x20000);
    CHECK(worm.block.max_impact_y == 0x8000);
    // A sixth of the speed raises the walking dust.
    CHECK(worm.block.walk_dust_rate == 0x28000 / 6);
    // The wall kept none of its speed: it slides.
    CHECK(entity.speed_x == Fixed());
    CHECK(worm_state_of(entity) == WormState::SLIDING);
}

TEST_CASE("a worm that hits its head while jumping or falling stops with a bump", "[worm physics]") {
    for (const WormState state :
         {WormState::FIRE_PUNCH, WormState::JUMPING, WormState::PARACHUTE, WormState::FALLING}) {
        TestMatch match({1});
        Worm& worm = match.worm(1, 1);
        worm.entity.block.state = std::to_underlying(state);
        worm.entity.block.speed_x = Fixed::from_int(1);
        worm.entity.block.speed_y = Fixed::from_int(-2);
        CHECK(confirm(match, match.landscape, HitSide::UP));
        CHECK(worm.entity.block.speed_x == Fixed());
        CHECK(worm.entity.block.speed_y == Fixed());
        CHECK(state_of(worm) == state);
        // The bump's voice.
        CHECK(match.state.data.random.match_random == wh::math::MatchRandom(0).next(0));
    }
}

TEST_CASE("a worm jumping into a standing worm from below bounces on", "[worm physics]") {
    TestMatch match({2});
    Worm& worm = match.worm(1, 1);
    EntityBlock& entity = worm.entity.block;
    entity.state = std::to_underlying(WormState::JUMPING);
    entity.speed_x = Fixed::from_int(1);
    entity.speed_y = Fixed::from_int(-2);
    entity.friction = Fixed::from_raw(0x8000);
    entity.bounce_y = Fixed::from_raw(0x8000);
    CHECK(confirm(match, match.worm_id(1, 2), HitSide::UP));
    CHECK(entity.speed_x == Fixed::from_raw(0x8000));
    CHECK(entity.speed_y == Fixed::from_int(1));
    CHECK(worm_state_of(entity) == WormState::JUMPING);
    CHECK(match.state.data.random.match_random == 0u);
}

TEST_CASE("a falling or jumping worm that comes down on something lands", "[worm physics]") {
    for (const WormState state : {WormState::JUMPING, WormState::PARACHUTE, WormState::FALLING}) {
        TestMatch match({1});
        Worm& worm = match.worm(1, 1);
        worm.entity.block.state = std::to_underlying(state);
        worm.entity.block.speed_x = Fixed::from_int(1);
        worm.entity.block.speed_y = Fixed::from_int(2);
        CHECK(confirm(match, match.landscape, HitSide::DOWN));
        CHECK(state_of(worm) == WormState::LANDING);
        CHECK(worm.entity.block.speed_x == Fixed());
        CHECK(worm.entity.block.speed_y == Fixed());
    }

    // State FIRE_PUNCH stops without landing.
    TestMatch match({1});
    Worm& worm = match.worm(1, 1);
    worm.entity.block.state = std::to_underlying(WormState::FIRE_PUNCH);
    worm.entity.block.speed_y = Fixed::from_int(2);
    CHECK(confirm(match, match.landscape, HitSide::DOWN));
    CHECK(state_of(worm) == WormState::FIRE_PUNCH);
    CHECK(worm.entity.block.speed_y == Fixed());
}

TEST_CASE("under the bounce probe a worm that could drop a pixel more goes on falling", "[worm physics]") {
    TestMatch match({1});
    match.state.settings.bounce_probe = true;
    Worm& worm = match.worm(1, 1);
    worm.entity.block.state = std::to_underlying(WormState::FALLING);
    worm.entity.block.speed_y = Fixed::from_int(2);
    worm.entity.block.bounce_y = Fixed::from_raw(0x8000);
    CHECK(confirm(match, match.landscape, HitSide::DOWN));
    CHECK(state_of(worm) == WormState::FALLING);
    CHECK(worm.entity.block.speed_y == Fixed::from_int(-1));

    TestMatch grounded = on_ground();
    grounded.state.settings.bounce_probe = true;
    Worm& standing = grounded.worm(1, 1);
    standing.entity.block.state = std::to_underlying(WormState::FALLING);
    standing.entity.block.speed_y = Fixed::from_int(2);
    CHECK(confirm(grounded, grounded.landscape, HitSide::DOWN));
    CHECK(state_of(standing) == WormState::LANDING);
}

TEST_CASE("a falling worm at a wall lands only when it is not rising and stands on something", "[worm physics]") {
    // Rising, it bounces off.
    TestMatch rising = on_ground();
    Worm& climber = rising.worm(1, 1);
    climber.entity.block.state = std::to_underlying(WormState::JUMPING);
    climber.entity.block.speed_y = Fixed::from_int(-1);
    CHECK(confirm(rising, rising.landscape, HitSide::RIGHT));
    CHECK(state_of(climber) == WormState::JUMPING);

    // Nothing under it: it bounces off.
    TestMatch hanging({1});
    Worm& faller = hanging.worm(1, 1);
    faller.entity.block.state = std::to_underlying(WormState::FALLING);
    faller.entity.block.speed_x = Fixed::from_int(1);
    faller.entity.block.bounce_x = Fixed::from_int(1);
    CHECK(confirm(hanging, hanging.landscape, HitSide::RIGHT));
    CHECK(state_of(faller) == WormState::FALLING);
    CHECK(faller.entity.block.speed_x == Fixed::from_int(-1));

    // On the ground it lands; state FIRE_PUNCH just stops.
    for (const WormState state :
         {WormState::JUMPING, WormState::PARACHUTE, WormState::FALLING, WormState::FIRE_PUNCH}) {
        TestMatch match = on_ground();
        Worm& worm = match.worm(1, 1);
        worm.entity.block.state = std::to_underlying(state);
        worm.entity.block.speed_x = Fixed::from_int(1);
        worm.entity.block.speed_y = Fixed::from_raw(-0xFFFF);
        CHECK(confirm(match, match.landscape, HitSide::RIGHT));
        CHECK(state_of(worm) == (state == WormState::FIRE_PUNCH ? WormState::FIRE_PUNCH : WormState::LANDING));
        CHECK(worm.entity.block.speed_x == Fixed());
        CHECK(worm.entity.block.speed_y == Fixed());
    }
}

TEST_CASE(
    "state PNEUMATIC_DRILL forgets its mark on a floor 10 frames on, but not the landscape's from logic version 175",
    "[worm physics]") {
    const auto mark_after = [](std::int32_t version, bool landscape, HitSide direction, std::uint32_t frame) {
        TestMatch match({2});
        match.state.settings.logic_version = version;
        match.state.data.frame.frame = frame;
        Worm& worm = match.worm(1, 1);
        worm.entity.block.state = std::to_underlying(WormState::PNEUMATIC_DRILL);
        worm.block.last_hit_frame = 5;
        confirm(match, landscape ? match.landscape : match.worm_id(1, 2), direction);
        return worm.block.last_hit_frame;
    };
    CHECK(mark_after(400, false, HitSide::DOWN, 15) == -1);
    CHECK(mark_after(400, true, HitSide::DOWN, 15) == 5);
    CHECK(mark_after(174, true, HitSide::DOWN, 15) == -1);
    CHECK(mark_after(92, false, HitSide::DOWN, 15) == 5);
    CHECK(mark_after(400, false, HitSide::RIGHT, 15) == 5);
    CHECK(mark_after(400, false, HitSide::DOWN, 14) == 5);
}

TEST_CASE("something that is not an entity counts as no layer", "[worm physics]") {
    TestMatch match({1});
    match.state.data.frame.frame = 15;
    Worm& worm = match.worm(1, 1);
    worm.entity.block.state = std::to_underlying(WormState::PNEUMATIC_DRILL);
    worm.block.last_hit_frame = 5;
    CHECK(confirm(match, match.root, HitSide::DOWN));
    CHECK(worm.block.last_hit_frame == -1);
}

namespace {

// Worm (1, 1), flung in `state`, lands on the landscape at `speed_y`
// under logic `version` and the scheme's fall damage `factor`; the health it
// has left.
std::int32_t health_after_landing(std::int32_t version, std::uint8_t factor, std::int32_t speed_y,
                                  WormState state = WormState::SLIDING) {
    TestMatch match({1});
    match.state.settings.logic_version = version;
    Worm& worm = match.worm(1, 1);
    worm.entity.block.state = std::to_underlying(state);
    worm.entity.block.speed_y = Fixed::from_raw(speed_y);
    worm.block.fall_damage = factor;
    confirm(match, match.landscape, HitSide::DOWN);
    return match.record(1, 1).health;
}

}  // namespace

TEST_CASE("a fall's damage grows with the speed past 8 pixels a frame", "[worm physics]") {
    // At 10 pixels a frame with a factor of 18 the excess is 2 pixels (plus
    // a raw unit from logic version 29): 18 * 2 / 18 + 1 is 3.
    CHECK(health_after_landing(400, 18, 0xA0000) == 97);
    CHECK(health_after_landing(100, 18, 0xA0000) == 97);

    for (const WormState state : {WormState::FLYING, WormState::TUMBLING, WormState::TUMBLING_NEW}) {
        CHECK(health_after_landing(400, 18, 0xA0000, state) == 97);
    }

    // Before logic version 29 the excess is over 8 pixels exactly, and the
    // extra 18 pixels come only from logic version 19: 36 / 18 is 2.
    CHECK(health_after_landing(28, 18, 0xA0000) == 97);
    CHECK(health_after_landing(10, 18, 0xA0000) == 98);
    // Before logic version 9 the excess is over 7 pixels: 54 / 18 is 3.
    CHECK(health_after_landing(8, 18, 0xA0000) == 97);
    // Slower than 8 pixels the damage is 0 or less, and nothing is lost.
    CHECK(health_after_landing(400, 18, 0x40000) == 100);
}

TEST_CASE("without the scheme's fall damage only logic versions before 20 count a fall", "[worm physics]") {
    CHECK(health_after_landing(400, 0, 0xA0000) == 100);
    // Logic version 19's extra 18 pixels cost a health point on their own.
    CHECK(health_after_landing(19, 0, 0xA0000) == 99);
    CHECK(health_after_landing(8, 0, 0xA0000) == 100);
}

TEST_CASE("the world's gravity raises the fall needed for damage from logic version 29", "[worm physics]") {
    TestMatch match({1});
    match.state.world.water.gravity = 0x8000;
    Worm& worm = match.worm(1, 1);
    worm.entity.block.state = std::to_underlying(WormState::SLIDING);
    worm.entity.block.speed_y = Fixed::from_raw(0xA0000);
    worm.block.fall_damage = 18;
    confirm(match, match.landscape, HitSide::DOWN);
    // The excess is half a pixel less: 27 * 0x38E38E39 >> 34 is 1, so 2.
    CHECK(match.record(1, 1).health == 98);
}

TEST_CASE("a fall's damage waits while the match holds damage back", "[worm physics]") {
    TestMatch match({1});
    match.state.data.random.score_spending_blocked = 1;
    Worm& worm = match.worm(1, 1);
    worm.entity.block.state = std::to_underlying(WormState::SLIDING);
    worm.entity.block.speed_y = Fixed::from_raw(0xA0000);
    worm.block.fall_damage = 18;
    confirm(match, match.landscape, HitSide::DOWN);
    CHECK(match.record(1, 1).health == 100);
    // Its puff all the same, at the worm's feet.
    const std::vector<ImpactPuffed> puffs = match.events.told<ImpactPuffed>();
    REQUIRE(puffs.size() == 1);
    CHECK(puffs[0] == ImpactPuffed{.x = worm.entity.block.x, .y = worm.entity.block.y, .second_sprite = false});
}

TEST_CASE("a damaging fall puffs, a harmless one does not; the variant takes sprite 119", "[worm physics]") {
    const auto land = [](std::int32_t speed_y, std::int32_t variant) {
        TestMatch match({1});
        match.state.data.random.particle_event_variant = variant;
        Worm& worm = match.worm(1, 1);
        worm.entity.block.state = std::to_underlying(WormState::SLIDING);
        worm.entity.block.speed_y = Fixed::from_raw(speed_y);
        worm.block.fall_damage = 18;
        confirm(match, match.landscape, HitSide::DOWN);
        return match.events.told<ImpactPuffed>();
    };
    CHECK(land(0x40000, 0).empty());
    const auto puffs = land(0xA0000, 1);
    REQUIRE(puffs.size() == 1);
    CHECK(puffs[0].second_sprite);
}

TEST_CASE("only a hit on a floor or ceiling, not on a standing worm, is a fall", "[worm physics]") {
    // Into a wall.
    TestMatch wall({1});
    Worm& worm = wall.worm(1, 1);
    worm.entity.block.state = std::to_underlying(WormState::SLIDING);
    worm.entity.block.speed_y = Fixed::from_raw(0xA0000);
    worm.block.fall_damage = 18;
    confirm(wall, wall.landscape, HitSide::RIGHT);
    CHECK(wall.record(1, 1).health == 100);

    // Onto a standing worm.
    TestMatch onto({2});
    Worm& faller = onto.worm(1, 1);
    faller.entity.block.state = std::to_underlying(WormState::SLIDING);
    faller.entity.block.speed_y = Fixed::from_raw(0xA0000);
    faller.block.fall_damage = 18;
    confirm(onto, onto.worm_id(1, 2), HitSide::DOWN);
    CHECK(onto.record(1, 1).health == 100);
}

TEST_CASE("a worm hitting the landscape at 8 pixels a frame or more lands hard", "[worm physics]") {
    TestMatch match({1});
    Worm& worm = match.worm(1, 1);
    worm.entity.block.state = std::to_underlying(WormState::FLYING);
    worm.entity.block.speed_y = Fixed::from_int(8);
    CHECK(confirm(match, match.landscape, HitSide::DOWN));
    CHECK(state_of(worm) == WormState::LANDING_HARD);
    CHECK(worm.block.hard_landing == 1);
    CHECK(worm.entity.block.speed_y == Fixed());
    // The landing voice.
    CHECK(match.state.data.random.match_random == wh::math::MatchRandom(0).next(0));
}

TEST_CASE("a softer, sideways or worm-cushioned landing is not a hard one", "[worm physics]") {
    const auto lands_hard = [](std::int32_t speed_x, std::int32_t speed_y, bool on_worm, std::int32_t version,
                               std::int32_t gravity) {
        TestMatch match({2});
        match.state.settings.logic_version = version;
        match.state.world.water.gravity = gravity;
        Worm& worm = match.worm(1, 1);
        worm.entity.block.state = std::to_underlying(WormState::FLYING);
        worm.entity.block.speed_x = Fixed::from_raw(speed_x);
        worm.entity.block.speed_y = Fixed::from_raw(speed_y);
        confirm(match, on_worm ? match.worm_id(1, 2) : match.landscape, HitSide::DOWN);
        return state_of(worm) == WormState::LANDING_HARD;
    };
    CHECK(lands_hard(0, 0x80000, false, 400, 0));
    CHECK_FALSE(lands_hard(0, 0x60000, false, 400, 0));
    // Moving sideways by more than a twentieth of its fall.
    CHECK_FALSE(lands_hard(0x6667, 0x80000, false, 400, 0));
    CHECK_FALSE(lands_hard(0, 0x80000, true, 400, 0));
    // From logic version 31 the world's gravity raises the speed needed.
    CHECK_FALSE(lands_hard(0, 0x80000, false, 400, 0x8000));
    CHECK(lands_hard(0, 0x80000, false, 30, 0x8000));
}

TEST_CASE("a fast impact says something, then waits 12 frames", "[worm physics]") {
    TestMatch match({1});
    Worm& worm = match.worm(1, 1);
    worm.entity.block.state = std::to_underlying(WormState::SLIDING);
    worm.entity.block.speed_x = Fixed::from_int(4);
    confirm(match, match.landscape, HitSide::RIGHT);
    CHECK(worm.block.voice_cooldown == 12);
    CHECK(match.state.data.random.match_random == wh::math::MatchRandom(0).next(0));
}

TEST_CASE("a worm knocked off its feet flies on from a fast bounce and slides from a slow one", "[worm physics]") {
    const auto after = [](WormState state, std::int32_t speed_x, std::int8_t threshold) {
        TestMatch match({1});
        match.state.settings.impact_slide_threshold = threshold;
        Worm& worm = match.worm(1, 1);
        worm.entity.block.state = std::to_underlying(state);
        worm.entity.block.speed_x = Fixed::from_raw(speed_x);
        worm.entity.block.bounce_x = Fixed::from_int(1);
        confirm(match, match.landscape, HitSide::RIGHT);
        return state_of(worm);
    };
    CHECK(after(WormState::SLIDING, 0x50000, 0) == WormState::FLYING);
    CHECK(after(WormState::SLIDING, 0x4FFFF, 0) == WormState::SLIDING);
    CHECK(after(WormState::FLYING, 0x50000, -1) == WormState::SLIDING);
    CHECK(after(WormState::TUMBLING_NEW, 0, 0) == WormState::SLIDING);
    // Other states are left to themselves.
    CHECK(after(WormState::FALLEN, 0x50000, 0) == WormState::FALLEN);
}

TEST_CASE("a ceiling makes a worm knocked off its feet reconsider only under the scheme's rule", "[worm physics]") {
    for (const bool on_floor : {false, true}) {
        TestMatch match({1});
        match.state.settings.impact_on_floor = on_floor;
        Worm& worm = match.worm(1, 1);
        worm.entity.block.state = std::to_underlying(WormState::TUMBLING);
        worm.entity.block.speed_y = Fixed::from_int(-1);
        confirm(match, match.landscape, HitSide::UP);
        CHECK(state_of(worm) == (on_floor ? WormState::SLIDING : WormState::TUMBLING));
    }
}

TEST_CASE("a bounce turns the worm to face its new course at most every 10 frames", "[worm physics]") {
    // The worm faces the way it went, rising against a wall, which sends it
    // back.
    const auto bounce = [](WormState state, std::int32_t speed_x, std::uint32_t frame) {
        TestMatch match({1});
        match.state.data.frame.frame = frame;
        Worm& worm = match.worm(1, 1);
        worm.entity.block.state = std::to_underlying(state);
        worm.entity.block.speed_x = Fixed::from_raw(speed_x);
        worm.entity.block.speed_y = Fixed::from_int(-1);
        worm.entity.block.bounce_x = Fixed::from_int(1);
        worm.block.facing = speed_x < 0 ? -1 : 1;
        confirm(match, match.landscape, HitSide::RIGHT);
        return worm.block;
    };
    const WormBlock turned = bounce(WormState::SLIDING, 0x6667, 11);
    CHECK(turned.facing == -1);
    CHECK(turned.facing_frame == 11);
    CHECK(bounce(WormState::SLIDING, -0x6667, 11).facing == 1);
    // Back slower than 0.4 pixels a frame, it keeps its facing.
    const WormBlock slow = bounce(WormState::SLIDING, 0x6666, 11);
    CHECK(slow.facing == 1);
    CHECK(slow.facing_frame == 0);
    // So it does too soon after the last turn, or mid-jump, or under a
    // parachute.
    CHECK(bounce(WormState::SLIDING, -0x6667, 10).facing == -1);
    CHECK(bounce(WormState::JUMPING, -0x6667, 11).facing == -1);
    CHECK(bounce(WormState::PARACHUTE, -0x6667, 11).facing == -1);
}

TEST_CASE("from logic version 93 a worm passes a moving worm's hit on", "[worm physics]") {
    for (const std::int32_t version : {92, 93}) {
        TestMatch match({2});
        match.state.settings.logic_version = version;
        match.worm(1, 2).entity.block.layer = Layer::MOVING_WORMS;
        CHECK(confirm(match, match.worm_id(1, 2), HitSide::RIGHT) == (version < 93));
    }
}

// --- The settle pass and the rest ---

TEST_CASE("a worm's arc rebounds off what it hits, keeping its restitution", "[worm physics]") {
    for (const bool onto_landscape : {true, false}) {
        TestMatch match({1});
        Worm& worm = match.worm(1, 1);
        worm.entity.block.speed_x = Fixed::from_int(2);
        worm.entity.block.speed_y = Fixed::from_int(-1);
        worm.entity.block.restitution = Fixed::from_raw(0x8000);
        arc_hit(match, onto_landscape ? match.landscape : NO_OBJECT);
        CHECK(worm.entity.block.speed_x == Fixed::from_int(-1));
        CHECK(worm.entity.block.speed_y == Fixed::from_raw(0x8000));
    }

    // A crate or a mine is not picked up yet either.
    for (const Layer layer : {Layer::CRATES, Layer::UNKNOWN_12}) {
        for (const std::uint32_t pending : {0u, 1u}) {
            TestMatch match({2});
            Worm& worm = match.worm(1, 1);
            worm.block.pickup_scan_pending = pending;
            worm.entity.block.speed_x = Fixed::from_int(2);
            worm.entity.block.restitution = Fixed::from_int(1);
            match.worm(1, 2).entity.block.layer = layer;
            arc_hit(match, match.worm_id(1, 2));
            CHECK(worm.entity.block.speed_x == Fixed::from_int(-2));
        }
    }
}

TEST_CASE("a worm's arc hitting something thuds in its voice slot at a sixteenth of its speed", "[worm physics]") {
    const auto thud = [](std::int32_t version, std::uint32_t has_turn, std::int32_t speed_x, std::int32_t speed_y) {
        TestMatch match({1});
        match.state.settings.logic_version = version;
        Worm& worm = match.worm(1, 1);
        worm.block.has_turn = has_turn;
        worm.entity.block.speed_x = Fixed::from_raw(speed_x);
        worm.entity.block.speed_y = Fixed::from_raw(speed_y);
        worm.entity.block.restitution = Fixed::from_raw(0x8000);
        arc_hit(match, match.landscape);
        const std::vector<SoundStarted> started = match.events.told<SoundStarted>();
        REQUIRE(started.size() == 1);
        const SoundStarted& sound = started.front();
        CHECK(sound.sound == wh::ids::Sound{wh::ids::EffectSample::WORM_LANDING});
        CHECK(sound.slot == worm_slot(match.worm_id(1, 1), WormSound::VOICE));
        CHECK(sound.source.from == Heard::OBJECT);
        return std::pair{sound.volume.raw(), sound.priority};
    };
    // The speed before the rebound, both ways added; the sixteenth rounds
    // toward zero.
    CHECK(thud(400, 0, 0x30000, -0x1000F) == std::pair{0x4000, 3});
    CHECK(thud(400, 0, -0x1F, 0) == std::pair{1, 3});
    // From logic version 488 a worm without the turn thuds at priority 0;
    // with it, only from 489 at 3.
    CHECK(thud(487, 0, 0x10000, 0).second == 3);
    CHECK(thud(488, 0, 0x10000, 0).second == 0);
    CHECK(thud(488, 1, 0x10000, 0).second == 0);
    CHECK(thud(489, 0, 0x10000, 0).second == 0);
    CHECK(thud(489, 1, 0x10000, 0).second == 3);
}

TEST_CASE("a worm a key pushed this frame takes its rebound again as an impulse", "[worm physics]") {
    const auto speed_after = [](std::int32_t version, std::int32_t speed_x, std::int32_t max_rope_speed,
                                std::int32_t& thrusting) {
        TestMatch match({1});
        match.state.settings.logic_version = version;
        match.state.settings.max_rope_speed = max_rope_speed;
        Worm& worm = match.worm(1, 1);
        worm.block.thrusting = 1;
        worm.entity.block.speed_x = Fixed::from_raw(speed_x);
        worm.entity.block.restitution = Fixed::from_int(1);
        arc_hit(match, match.landscape);
        thrusting = worm.block.thrusting;
        return worm.entity.block.speed_x;
    };
    std::int32_t thrusting = 0;
    CHECK(speed_after(400, 0x20000, 0, thrusting) == Fixed::from_int(-4));
    CHECK(thrusting == 1);
    // With the scheme's wind force limit, only once.
    CHECK(speed_after(400, 0x20000, 1, thrusting) == Fixed::from_int(-4));
    CHECK(thrusting == 0);
    // Before logic version 45, only while slower than 16 pixels a frame.
    CHECK(speed_after(44, 0x20000, 0, thrusting) == Fixed::from_int(-4));
    CHECK(speed_after(44, 0x100000, 0, thrusting) == Fixed::from_int(-16));
    CHECK(speed_after(45, 0x100000, 0, thrusting) == Fixed::from_int(-32));
}

TEST_CASE("a pushed worm slides unless it is in a state of its own", "[worm physics]") {
    for (const WormState state : {WormState::JET_PACK, WormState::NINJA_ROPE, WormState::BUNGEE, WormState::PARACHUTE,
                                  WormState::SLIDING, WormState::SWIMMING, WormState::IDLE}) {
        TestMatch match({1});
        Worm& worm = match.worm(1, 1);
        worm.entity.block.state = std::to_underlying(state);
        worm.entity.block.speed_x = Fixed::from_int(1);
        match.call(match.worm_id(1, 1), [&](auto&, MatchDelivery& delivery) {
            worm_push(worm, Fixed::from_int(2), Fixed::from_int(-3), delivery);
        });
        CHECK(state_of(worm) == (state == WormState::IDLE ? WormState::SLIDING : state));
        CHECK(worm.entity.block.speed_x == Fixed::from_int(3));
        CHECK(worm.entity.block.speed_y == Fixed::from_int(-3));
    }
}

namespace {

// What a skim leaves of the worm and the match.
struct Skimmed {
    WormState state;
    std::int32_t weapon_mark;  // WormBlock::ropes_left
    std::int32_t glyph;
    std::uint32_t replay_wanted;
};

// A skim of worm (1, 1) in `state`, under the scheme's skim policy; the
// instant replay follows a turn with `replay_kills` kills.
Skimmed skim(WormState state, SkimPolicy policy, std::int32_t version, std::int32_t weapon_move = 0,
             std::uint8_t replay_kills = 20) {
    TestMatch match({1});
    match.state.settings.logic_version = version;
    match.state.settings.skim_policy = policy;
    match.state.settings.replay_kills = replay_kills;
    Worm& worm = match.worm(1, 1);
    worm.entity.block.state = std::to_underlying(state);
    worm.block.ropes_left = 9;
    worm.block.rope_flying = weapon_move;
    worm.animation.glyph = 5;
    match.call(match.worm_id(1, 1), [&](auto&, MatchDelivery& delivery) { worm_skimmed(worm, delivery); });
    return {.state = state_of(worm),
            .weapon_mark = worm.block.ropes_left,
            .glyph = worm.animation.glyph,
            .replay_wanted = match.state.transient.replay_wanted};
}

}  // namespace

TEST_CASE("a worm skimming the water tumbles under the plain skim policy", "[worm physics]") {
    CHECK(skim(WormState::IDLE, SkimPolicy::TUMBLES, 400).state == WormState::TUMBLING_NEW);
    CHECK(skim(WormState::IDLE, SkimPolicy::TUMBLES, 76).state == WormState::TUMBLING);
    // Already tumbling, its state is not entered again: its sprite stays.
    const Skimmed tumbler = skim(WormState::TUMBLING_NEW, SkimPolicy::TUMBLES, 400);
    CHECK(tumbler.state == WormState::TUMBLING_NEW);
    CHECK(tumbler.glyph == 5);
    // From logic version 484 a swimming worm swims on.
    CHECK(skim(WormState::SWIMMING, SkimPolicy::TUMBLES, 484).state == WormState::SWIMMING);
    CHECK(skim(WormState::SWIMMING, SkimPolicy::TUMBLES, 483).state == WormState::TUMBLING_NEW);
}

TEST_CASE("under skim policy 1 a knocked worm skimming the water keeps going", "[worm physics]") {
    const Skimmed knocked_worm = skim(WormState::KNOCKED, SkimPolicy::KEEPS_GOING, 400);
    CHECK(knocked_worm.weapon_mark == 0);
    CHECK(knocked_worm.state == WormState::KNOCKED);
    // Not knocked, or in the middle of a weapon move, nothing changes.
    const Skimmed standing = skim(WormState::IDLE, SkimPolicy::KEEPS_GOING, 400);
    CHECK(standing.weapon_mark == 9);
    CHECK(standing.state == WormState::IDLE);
    CHECK(skim(WormState::KNOCKED, SkimPolicy::KEEPS_GOING, 400, 1).weapon_mark == 9);
    // Other policies leave the worm be (2 is outside the named set).
    const Skimmed other = skim(WormState::IDLE, static_cast<SkimPolicy>(2), 400);
    CHECK(other.state == WormState::IDLE);
    CHECK(other.weapon_mark == 9);
}

TEST_CASE("a skim asks for the instant replay while the replay needs fewer than 20 kills", "[worm physics]") {
    // A policy outside the named set, which leaves the worm be.
    constexpr auto NEITHER = static_cast<SkimPolicy>(2);
    CHECK(skim(WormState::IDLE, NEITHER, 400, 0, 20).replay_wanted == 0u);
    CHECK(skim(WormState::IDLE, NEITHER, 400, 0, 19).replay_wanted == 1u);
}

TEST_CASE("a flung worm's arc that finds a gap leaves it knocked", "[worm physics]") {
    TestMatch match({1});
    Worm& worm = match.worm(1, 1);
    const auto gap = [&] {
        match.call(match.worm_id(1, 1), [&](auto&, MatchDelivery& delivery) { worm_arc_gap(worm, delivery); });
    };
    gap();
    CHECK(state_of(worm) == WormState::IDLE);
    worm.entity.block.projectile_physics = 1;
    gap();
    CHECK(state_of(worm) == WormState::KNOCKED);
    CHECK(worm.entity.block.projectile_physics == 0);
}

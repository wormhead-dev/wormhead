// SPDX-License-Identifier: GPL-3.0-or-later
// wh::audio::classic::FollowedSounds: the game's 64 sounds heard from
// points: their serials, their falloff at the start and on every update,
// following an object and losing it, and the reaping of finished voices.
#include <wh/audio/classic/followed_sounds.hh>

#include <support/recording_sink.hh>

#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <format>
#include <map>
#include <optional>
#include <string>
#include <vector>

using wh::audio::classic::Ears;
using wh::audio::classic::FollowedSounds;
using wh::audio::classic::PlayRequest;
using wh::audio::classic::Point;
using wh::audio::classic::scaled_volume;
using wh::audio::classic::VoicePool;
using wh::audio::classic::volume_millibels;
using wh::audio::test::RatedBank;
using wh::audio::test::RecordingSink;
using Log = std::vector<std::string>;

namespace {

constexpr std::int32_t pixels(std::int32_t whole) { return whole * 0x10000; }

PlayRequest sound(std::uint16_t sample, std::int32_t volume = 0x10000) {
    return PlayRequest{.sample = sample,
                       .loop = true,
                       .full_volume = false,
                       .priority = 5,
                       .pitch = 0x8000,  // dropped: a followed sound plays at its own pitch
                       .volume = volume,
                       .pan = 0x4000};   // replaced by the falloff's
}

const Ears MIDDLE{.camera = {}, .display_width = 640, .stereo = 0};
const Ears STEREO{.camera = {}, .display_width = 640, .stereo = 0x10000};

struct World {
    std::map<std::uint32_t, Point> places;

    [[nodiscard]] wh::audio::classic::Locate locate() const {
        return [this](wh::sim::ObjectId object) -> std::optional<Point> {
            const auto found = places.find(object.value);
            if (found == places.end()) {
                return std::nullopt;
            }

            return found->second;
        };
    }
};

}  // namespace

TEST_CASE("a falloff scales a volume on 64 bits", "[followed_sounds]") {
    CHECK(scaled_volume(0x8000, 0x10000) == 0x8000);
    CHECK(scaled_volume(0x10000, 0x7FFFFFFF) == 0x7FFFFFFF);
    CHECK(scaled_volume(0, 0x10000) == 0);
}

TEST_CASE("a sound heard in the middle starts at its pitch of 1 and full falloff", "[followed_sounds]") {
    RatedBank bank;
    RecordingSink sink;
    VoicePool pool(bank, sink);
    FollowedSounds followed(pool);
    CHECK(followed.play(sound(4), {}, wh::sim::NO_OBJECT, MIDDLE) == 1);
    CHECK(followed.last_serial() == 1);
    CHECK(sink.take() == Log{"start 1 sample=4 loop=1 rate=22050 level=-415 pan=0"});
    CHECK(followed.play(sound(4, 0x30000), {}, wh::sim::NO_OBJECT, MIDDLE) == 2);  // capped at 1
    CHECK(sink.take() == Log{"start 2 sample=4 loop=1 rate=22050 level=-415 pan=0"});
}

TEST_CASE("the falloff sets the start's volume and pan", "[followed_sounds]") {
    RatedBank bank;
    RecordingSink sink;
    VoicePool pool(bank, sink);
    FollowedSounds followed(pool);
    CHECK(followed.play(sound(4), {.x = pixels(320), .y = 0}, wh::sim::NO_OBJECT, STEREO) == 1);
    // On the right ear: full, panned 37450/65536 to the right.
    CHECK(sink.take() == Log{std::format("start 1 sample=4 loop=1 rate=22050 level={} pan={}", volume_millibels(0xC000),
                                         wh::audio::classic::pan_millibels(37450))});
}

TEST_CASE("nothing is kept when no voice plays", "[followed_sounds]") {
    RatedBank bank;
    bank.leave_out(4);
    RecordingSink sink;
    VoicePool pool(bank, sink);
    FollowedSounds followed(pool);
    CHECK(followed.play(sound(4), {}, wh::sim::NO_OBJECT, MIDDLE) == 0);
    CHECK(followed.last_serial() == 0);
    CHECK(followed.is_free(0));
}

TEST_CASE("a serial is stopped, re-levelled and free only while it is the entry's", "[followed_sounds]") {
    RatedBank bank;
    RecordingSink sink;
    VoicePool pool(bank, sink);
    FollowedSounds followed(pool);
    const std::uint32_t serial = followed.play(sound(4), {}, wh::sim::NO_OBJECT, MIDDLE);
    CHECK_FALSE(followed.is_free(serial));
    CHECK(followed.is_free(serial + 64));  // the same entry, another serial
    CHECK(followed.set_volume(serial, 0x8000));
    CHECK_FALSE(followed.set_volume(serial + 64, 0x8000));
    CHECK_FALSE(followed.stop(serial + 64));
    static_cast<void>(sink.take());
    CHECK(followed.stop(serial));
    CHECK(sink.take() == Log{"stop 1"});
    CHECK(followed.is_free(serial));
    CHECK_FALSE(followed.stop(serial));
    CHECK_FALSE(followed.set_volume(serial, 0));
}

TEST_CASE("serials skip entries still holding a voice", "[followed_sounds]") {
    RatedBank bank;
    RecordingSink sink;
    VoicePool pool(bank, sink);
    FollowedSounds followed(pool);

    for (std::uint32_t index = 1; index <= 63; ++index) {
        CHECK(followed.play(sound(4), {}, wh::sim::NO_OBJECT, MIDDLE) == index);
    }

    // Entry 0 (serial 64) is free; then 65 (entry 1) is taken, so 66 is used.
    CHECK(followed.play(sound(4), {}, wh::sim::NO_OBJECT, MIDDLE) == 64);
    CHECK(followed.stop(2));
    CHECK(followed.play(sound(4), {}, wh::sim::NO_OBJECT, MIDDLE) == 66);
}

TEST_CASE("an update re-levels from the falloff without the start's 3/4", "[followed_sounds]") {
    RatedBank bank;
    RecordingSink sink;
    VoicePool pool(bank, sink);
    FollowedSounds followed(pool);
    const std::uint32_t serial = followed.play(sound(4), {}, wh::sim::NO_OBJECT, MIDDLE);
    CHECK(followed.set_volume(serial, 0x8000));
    static_cast<void>(sink.take());
    const World world;
    followed.update(MIDDLE, world.locate());
    CHECK(sink.take() == Log{std::format("level 1 {}", volume_millibels(0x8000)), "pan 1 0"});
}

TEST_CASE("a followed object's position is read on each update until it leaves", "[followed_sounds]") {
    RatedBank bank;
    RecordingSink sink;
    VoicePool pool(bank, sink);
    FollowedSounds followed(pool);
    World world;
    world.places[7] = {.x = pixels(320), .y = 0};
    static_cast<void>(followed.play(sound(4), {}, wh::sim::ObjectId{7}, STEREO));
    static_cast<void>(sink.take());
    followed.update(STEREO, world.locate());
    CHECK(sink.take() == Log{"level 1 0", std::format("pan 1 {}", wh::audio::classic::pan_millibels(37450))});
    // The object leaves: the sound stays where it was last heard.
    world.places.erase(7);
    followed.update(STEREO, world.locate());
    CHECK(sink.take() == Log{"level 1 0", std::format("pan 1 {}", wh::audio::classic::pan_millibels(37450))});
    // Even when an object of that number comes back.
    world.places[7] = {.x = pixels(-320), .y = 0};
    followed.update(STEREO, world.locate());
    CHECK(sink.take() == Log{"level 1 0", std::format("pan 1 {}", wh::audio::classic::pan_millibels(37450))});
}

TEST_CASE("forgotten objects are no longer followed", "[followed_sounds]") {
    RatedBank bank;
    RecordingSink sink;
    VoicePool pool(bank, sink);
    FollowedSounds followed(pool);
    World world;
    world.places[7] = {.x = pixels(320), .y = 0};
    static_cast<void>(followed.play(sound(4), {}, wh::sim::ObjectId{7}, STEREO));
    followed.forget_objects();
    static_cast<void>(sink.take());
    followed.update(STEREO, world.locate());
    CHECK(sink.take() == Log{std::format("level 1 {}", volume_millibels(49151)), "pan 1 0"});
}

TEST_CASE("objects numbered anew are followed under their new numbers", "[followed_sounds]") {
    RatedBank bank;
    RecordingSink sink;
    VoicePool pool(bank, sink);
    FollowedSounds followed(pool);
    World world;
    world.places[7] = {.x = pixels(320), .y = 0};
    world.places[8] = {.x = pixels(320), .y = 0};
    static_cast<void>(followed.play(sound(4), {}, wh::sim::ObjectId{7}, STEREO));
    static_cast<void>(followed.play(sound(4), {}, wh::sim::ObjectId{8}, STEREO));
    followed.update(STEREO, world.locate());
    followed.renumber(
        [](wh::sim::ObjectId id) { return id == wh::sim::ObjectId{7} ? wh::sim::ObjectId{9} : wh::sim::NO_OBJECT; });
    // Object 7 is 9 now, and a new 7 is elsewhere; 8 had no new number.
    world.places[9] = {.x = pixels(-320), .y = 0};
    world.places[7] = {.x = pixels(320), .y = 0};
    world.places[8] = {.x = pixels(-320), .y = 0};
    static_cast<void>(sink.take());
    followed.update(STEREO, world.locate());
    CHECK(sink.take() == Log{"level 1 0", std::format("pan 1 {}", wh::audio::classic::pan_millibels(-37450)),
                             "level 2 0", std::format("pan 2 {}", wh::audio::classic::pan_millibels(37450))});
}

TEST_CASE("an update stops and forgets the sounds whose voice is free", "[followed_sounds]") {
    RatedBank bank;
    RecordingSink sink;
    VoicePool pool(bank, sink);
    FollowedSounds followed(pool);
    const std::uint32_t serial = followed.play(sound(4), {}, wh::sim::NO_OBJECT, MIDDLE);
    sink.finish(1);
    static_cast<void>(sink.take());
    const World world;
    followed.update(MIDDLE, world.locate());
    CHECK(sink.take() == Log{"stop 1"});
    CHECK(followed.is_free(serial));
    followed.update(MIDDLE, world.locate());
    CHECK(sink.log.empty());
}

TEST_CASE("a copied FollowedSounds keeps its serials on its own pool", "[followed_sounds]") {
    RatedBank bank;
    RecordingSink one;
    RecordingSink two;
    VoicePool pool(bank, one);
    FollowedSounds followed(pool);
    const std::uint32_t serial = followed.play(sound(4), {}, wh::sim::NO_OBJECT, MIDDLE);
    VoicePool copy_pool(pool, bank, two);
    FollowedSounds copy(followed, copy_pool);
    CHECK(copy.last_serial() == followed.last_serial());
    CHECK_FALSE(copy.is_free(serial));
    static_cast<void>(one.take());
    CHECK(copy.stop(serial));
    CHECK(two.take() == Log{"stop 1"});
}

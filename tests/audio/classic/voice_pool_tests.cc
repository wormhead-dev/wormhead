// SPDX-License-Identifier: GPL-3.0-or-later
// wh::audio::classic::VoicePool: the game's eight slots, priorities and 64
// handles, its levels from WA.exe's millibel table, the master volume and
// the rate scale, as the operations they send to a sink.
#include <wh/audio/classic/voice_pool.hh>

#include <support/recording_sink.hh>

#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <format>
#include <string>
#include <vector>

using wh::audio::classic::pan_millibels;
using wh::audio::classic::PlayRequest;
using wh::audio::classic::VoicePool;
using wh::audio::classic::volume_millibels;
using wh::audio::test::RatedBank;
using wh::audio::test::RecordingSink;
using Log = std::vector<std::string>;

namespace {

PlayRequest request(std::uint16_t sample, std::int32_t priority = 5) {
    return PlayRequest{.sample = sample,
                       .loop = false,
                       .full_volume = false,
                       .priority = priority,
                       .pitch = 0x10000,
                       .volume = 0x10000,
                       .pan = 0};
}

}  // namespace

TEST_CASE("volumes and pans read WA.exe's millibel table", "[voice_pool]") {
    CHECK(volume_millibels(0x10000) == 0);
    CHECK(volume_millibels(0x8000) == -1000);  // ten decibels for each halving
    CHECK(volume_millibels(0xC000) == -415);
    CHECK(volume_millibels(0x400) == -6000);
    CHECK(volume_millibels(0x3FF) == -10000);
    CHECK(volume_millibels(0x20000) == 0);  // past the table: its top
    CHECK(volume_millibels(-1) == -10000);  // below it: its bottom
    CHECK(volume_millibels(INT32_MIN) == -10000);
    CHECK(pan_millibels(0) == 0);
    CHECK(pan_millibels(0x10000) == 10000);
    CHECK(pan_millibels(-0x10000) == -10000);
    CHECK(pan_millibels(0x8000) == 1000);
    CHECK(pan_millibels(-0x8000) == -1000);
    CHECK(pan_millibels(0x20000) == 10000);
    CHECK(pan_millibels(INT32_MIN) == -10000);
    CHECK(pan_millibels(INT32_MAX) == 10000);
}

TEST_CASE("an untracked sound starts at three quarters of its volume, the loop dropped", "[voice_pool]") {
    RatedBank bank(22050);
    RecordingSink sink;
    VoicePool pool(bank, sink);
    PlayRequest sound = request(7);
    sound.loop = true;
    sound.pitch = 0x8000;
    sound.pan = -0x10000;
    CHECK(pool.play_untracked(sound));
    // 3/4 of 1 is 0xC000, the table's 48th entry.
    CHECK(sink.take() == Log{"start 1 sample=7 loop=0 rate=11025 level=-415 pan=-10000"});
    CHECK(pool.slot_voice(0) == 1);
}

TEST_CASE("the master volume scales a start unless the sound is full volume", "[voice_pool]") {
    RatedBank bank;
    RecordingSink sink;
    VoicePool pool(bank, sink);
    pool.set_master_volume(0x8000);
    CHECK(pool.master_volume() == 0x8000);
    static_cast<void>(pool.play_untracked(request(1)));
    PlayRequest full = request(2);
    full.full_volume = true;
    static_cast<void>(pool.play_untracked(full));
    const Log log = sink.take();
    REQUIRE(log.size() == 2);
    CHECK(log[0] == std::format("start 1 sample=1 loop=0 rate=22050 level={} pan=0", volume_millibels(0x6000)));
    CHECK(log[1] == std::format("start 2 sample=2 loop=0 rate=22050 level={} pan=0", volume_millibels(0xC000)));
}

TEST_CASE("nothing plays at master volume 0, for a number outside 1-499 or a sample not held", "[voice_pool]") {
    RatedBank bank;
    bank.leave_out(9);
    RecordingSink sink;
    VoicePool pool(bank, sink);
    CHECK_FALSE(pool.play_untracked(request(0)));
    CHECK_FALSE(pool.play_untracked(request(500)));
    CHECK_FALSE(pool.play_untracked(request(9)));
    CHECK(pool.play_tracked(request(9)) == 0);
    pool.set_master_volume(-5);
    CHECK(pool.master_volume() == 0);
    CHECK_FALSE(pool.play_untracked(request(1)));
    CHECK(sink.log.empty());
}

TEST_CASE("tracked sounds take the highest free handle first", "[voice_pool]") {
    RatedBank bank;
    RecordingSink sink;
    VoicePool pool(bank, sink);
    CHECK(pool.play_tracked(request(1)) == 64);
    CHECK(pool.play_tracked(request(1)) == 63);
    CHECK(pool.stop(64));
    CHECK(pool.play_tracked(request(1)) == 64);
}

TEST_CASE("a full set of slots gives the newest of the lowest priority, or refuses", "[voice_pool]") {
    RatedBank bank;
    RecordingSink sink;
    VoicePool pool(bank, sink);

    for (std::int32_t index = 0; index < 8; ++index) {
        CHECK(pool.play_untracked(request(1, index == 2 || index == 5 ? 1 : 4)));
    }

    static_cast<void>(sink.take());
    // A priority below every slot's is refused.
    CHECK_FALSE(pool.play_untracked(request(2, 0)));
    CHECK(sink.log.empty());
    // Priority 1 is the lowest; of slots 2 and 5 the later is taken.
    CHECK(pool.play_untracked(request(3, 1)));
    CHECK(sink.take() == Log{"stop 6", "start 9 sample=3 loop=0 rate=22050 level=-415 pan=0"});
    CHECK(pool.slot_voice(5) == 9);
}

TEST_CASE("a stolen tracked sound's handle is free but stays taken until stopped", "[voice_pool]") {
    RatedBank bank;
    RecordingSink sink;
    VoicePool pool(bank, sink);
    const std::int32_t handle = pool.play_tracked(request(1, 1));

    for (std::int32_t index = 0; index < 7; ++index) {
        CHECK(pool.play_untracked(request(1, 5)));
    }

    CHECK_FALSE(pool.is_free(handle));
    CHECK(pool.play_untracked(request(2, 5)));  // takes the tracked sound's slot
    CHECK(pool.is_free(handle));
    CHECK_FALSE(pool.set_volume(handle, 0x10000));
    CHECK_FALSE(pool.set_pan(handle, 0));
    static_cast<void>(sink.take());
    CHECK(pool.stop(handle));  // given back without touching a voice
    CHECK(sink.log.empty());
    CHECK_FALSE(pool.stop(handle));
}

TEST_CASE("the 65th tracked sound gets no handle", "[voice_pool]") {
    RatedBank bank;
    RecordingSink sink;
    VoicePool pool(bank, sink);

    for (std::int32_t index = 0; index < 64; ++index) {
        CHECK(pool.play_tracked(request(1)) == 64 - index);
    }

    CHECK(pool.play_tracked(request(1)) == 0);
}

TEST_CASE("handles outside 1-64 are neither free nor stoppable", "[voice_pool]") {
    RatedBank bank;
    RecordingSink sink;
    VoicePool pool(bank, sink);
    CHECK_FALSE(pool.is_free(0));
    CHECK_FALSE(pool.is_free(65));
    CHECK_FALSE(pool.stop(0));
    CHECK_FALSE(pool.stop(-1));
    CHECK_FALSE(pool.set_pan(65, 0));
    CHECK(pool.is_free(10));  // in range and never played
}

TEST_CASE("a tracked sound is free once it finishes, and stopping it frees its slot", "[voice_pool]") {
    RatedBank bank;
    RecordingSink sink;
    VoicePool pool(bank, sink);
    const std::int32_t handle = pool.play_tracked(request(1));
    CHECK_FALSE(pool.is_free(handle));
    sink.finish(pool.slot_voice(0));
    CHECK(pool.is_free(handle));
    // A finished tracked sound keeps its slot until it is stopped.
    pool.release_finished();
    CHECK(pool.slot_voice(0) == 1);
    static_cast<void>(sink.take());
    CHECK(pool.stop(handle));
    CHECK(sink.take() == Log{"stop 1"});
    CHECK(pool.slot_voice(0) == wh::audio::NO_VOICE);
}

TEST_CASE("volume and pan changes reach a tracked sound; the volume has no 3/4", "[voice_pool]") {
    RatedBank bank;
    RecordingSink sink;
    VoicePool pool(bank, sink);
    const std::int32_t handle = pool.play_tracked(request(1));
    PlayRequest full = request(2);
    full.full_volume = true;
    const std::int32_t loud = pool.play_tracked(full);
    pool.set_master_volume(0x8000);
    static_cast<void>(sink.take());
    CHECK(pool.set_volume(handle, 0x10000));
    CHECK(pool.set_volume(loud, 0x30000));
    CHECK(pool.set_pan(handle, -0x30000));
    CHECK(sink.take() == Log{std::format("level 1 {}", volume_millibels(0x8000)), "level 2 0", "pan 1 -10000"});
}

TEST_CASE("a master volume change re-levels every sound not at full volume, once", "[voice_pool]") {
    RatedBank bank;
    RecordingSink sink;
    VoicePool pool(bank, sink);
    static_cast<void>(pool.play_untracked(request(1)));
    PlayRequest full = request(2);
    full.full_volume = true;
    static_cast<void>(pool.play_untracked(full));
    static_cast<void>(sink.take());
    pool.set_master_volume(0x8000);
    CHECK(sink.take() == Log{std::format("level 1 {}", volume_millibels(0x6000))});
    pool.set_master_volume(0x8000);
    pool.set_master_volume(0x30000);
    CHECK(pool.master_volume() == 0x10000);
    CHECK(sink.take() == Log{std::format("level 1 {}", volume_millibels(0xC000))});
}

TEST_CASE("the rate scale retunes playing sounds as DirectSound takes a frequency", "[voice_pool]") {
    RatedBank bank(20000);
    RecordingSink sink;
    VoicePool pool(bank, sink);
    static_cast<void>(pool.play_untracked(request(1)));
    static_cast<void>(pool.play_untracked(request(2)));
    sink.finish(2);
    static_cast<void>(sink.take());
    pool.set_rate_scale(1, 1);  // unchanged
    pool.set_rate_scale(2, 1);  // half speed; the finished sound is left alone
    CHECK(sink.take() == Log{"rate 1 10000"});
    pool.set_rate_scale(1, 20);  // 400000 Hz is capped at 200000
    CHECK(sink.take() == Log{"rate 1 200000"});
    // 20 Hz is refused, as SetFrequency refuses it: nothing is asked of the
    // sink and the voice keeps playing at 200000.
    pool.set_rate_scale(1000, 1);
    CHECK(sink.take().empty());
    pool.set_rate_scale(1, -1);  // a negative frequency is refused too
    CHECK(sink.take().empty());
    pool.set_rate_scale(1, 0);  // 0 is DSBFREQUENCY_ORIGINAL: the sample's own rate
    CHECK(sink.take() == Log{"rate 1 20000"});
    pool.set_rate_scale(3, 0);  // the same multiplier with another divisor is a change
    CHECK(sink.take() == Log{"rate 1 20000"});
    pool.set_rate_scale(3, 1);  // and the same divisor with another multiplier
    CHECK(sink.take() == Log{"rate 1 6666"});
}

TEST_CASE("a start's frequency follows the same rules", "[voice_pool]") {
    RatedBank bank(20000);
    bank.set_rate(3, 300000);
    RecordingSink sink;
    VoicePool pool(bank, sink);
    PlayRequest still = request(1);
    still.pitch = 0;
    static_cast<void>(pool.play_untracked(still));
    PlayRequest slow = request(2);
    slow.pitch = 0x100;  // 78 Hz: refused, the sample's rate stays
    static_cast<void>(pool.play_untracked(slow));
    static_cast<void>(pool.play_untracked(request(3)));
    const Log log = sink.take();
    REQUIRE(log.size() == 3);
    CHECK(log[0].contains("rate=20000"));
    CHECK(log[1].contains("rate=20000"));
    CHECK(log[2].contains("rate=200000"));
}

TEST_CASE("the sound system's end stops every slot's sound, slot by slot", "[voice_pool]") {
    RatedBank bank;
    RecordingSink sink;
    VoicePool pool(bank, sink);
    static_cast<void>(pool.play_untracked(request(1)));
    const std::int32_t handle = pool.play_tracked(request(2));
    static_cast<void>(pool.play_untracked(request(3)));
    sink.finish(1);
    static_cast<void>(sink.take());
    pool.release_all();
    CHECK(sink.take() == Log{"stop 1", "stop 2", "stop 3"});
    CHECK(sink.live() == 0);
    CHECK(pool.is_free(handle));
    pool.release_all();
    CHECK(sink.log.empty());
    // The handle no longer names its slot (the second): the sound that takes
    // it next is not the handle's to change or stop.
    static_cast<void>(pool.play_untracked(request(4)));
    static_cast<void>(pool.play_untracked(request(5)));
    static_cast<void>(sink.take());
    CHECK(pool.is_free(handle));
    CHECK_FALSE(pool.set_volume(handle, 0x8000));
    CHECK_FALSE(pool.set_pan(handle, 0x8000));
    CHECK(pool.stop(handle));
    CHECK(sink.log.empty());
    CHECK(sink.live() == 2);
}

TEST_CASE("finished untracked sounds are let go; playing ones only on request", "[voice_pool]") {
    RatedBank bank;
    RecordingSink sink;
    VoicePool pool(bank, sink);
    static_cast<void>(pool.play_untracked(request(1)));
    static_cast<void>(pool.play_untracked(request(1)));
    const std::int32_t handle = pool.play_tracked(request(1));
    sink.finish(1);
    static_cast<void>(sink.take());
    pool.release_finished();
    CHECK(sink.take() == Log{"stop 1"});
    static_cast<void>(pool.play_untracked(request(1)));
    sink.finish(4);
    static_cast<void>(sink.take());
    CHECK(pool.release_untracked_playing() == 1);  // the finished one stays
    CHECK(sink.take() == Log{"stop 2"});
    CHECK_FALSE(pool.is_free(handle));
    CHECK(sink.live() == 2);  // the tracked sound and the finished one
}

TEST_CASE("a copied VoicePool keeps its handles and volume on its own bank and sink", "[voice_pool]") {
    RatedBank bank(22050);
    RatedBank copy_bank(44100);
    RecordingSink one;
    RecordingSink two;
    VoicePool pool(bank, one);
    pool.set_master_volume(0x8000);
    const std::int32_t handle = pool.play_tracked(request(1));
    VoicePool copy(pool, copy_bank, two);
    CHECK(copy.master_volume() == 0x8000);
    CHECK(copy.stop(handle));
    static_cast<void>(one.take());
    CHECK(two.take() == Log{"stop 1"});
    CHECK(copy.play_untracked(request(2)));
    const Log played = two.take();
    REQUIRE(played.size() == 1);
    CHECK(played[0].contains("rate=44100"));
}

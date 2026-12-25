// SPDX-License-Identifier: GPL-3.0-or-later
// wh::audio::classic::FollowedSounds -- WA.exe 3.8.1's sounds heard from a
// point of the landscape: up to 64 at a time, each with its point, the
// object it follows if any, and its volume before the stereo falloff,
// re-levelled and re-panned every frame from the camera. A followed sound is
// known by its serial number, which grows by one for each sound started
// (WA.exe flags it with 0x40000000 to tell it from a voice handle).
#pragma once

#include <wh/audio/classic/stereo.hh>
#include <wh/audio/classic/voice_pool.hh>
#include <wh/sim/stage/object_id.hh>

#include <array>
#include <cstdint>
#include <functional>
#include <optional>

namespace wh::audio::classic {

inline constexpr std::size_t FOLLOWED_COUNT = 64;

// Where the sounds are heard from: the camera, the display's width and the
// stereo setting.
struct Ears {
    Point camera{};
    std::int32_t display_width = 0;
    std::int32_t stereo = 0;
};

// An object's position now, or nothing when it has left the match.
using Locate = std::function<std::optional<Point>(sim::ObjectId)>;

class FollowedSounds {
public:
    explicit FollowedSounds(VoicePool& pool) : pool_(&pool) {}

    // A copy of `other`'s followed sounds playing through `pool` (a copy of
    // the pool they played on).
    FollowedSounds(const FollowedSounds& other, VoicePool& pool)
        : pool_(&pool)
        , entries_(other.entries_)
        , serial_(other.serial_) {}

    // A sound at a point: `request`'s volume capped at 1 and scaled by the
    // falloff at `point`, its pan the falloff's, its pitch 1; played tracked
    // and, when it plays, kept in the next free entry with `follow`
    // (no_object: none). Returns the serial, or 0 when nothing plays.
    [[nodiscard]] std::uint32_t play(PlayRequest request, Point point, sim::ObjectId follow, const Ears& ears);

    // Stops the sound if `serial` is still playing; whether it was.
    bool stop(std::uint32_t serial);
    // The serial's entry has been reused or emptied.
    [[nodiscard]] bool is_free(std::uint32_t serial) const;
    // The volume the next update applies; whether the sound still plays.
    bool set_volume(std::uint32_t serial, std::int32_t volume);

    // The frame's update: each kept sound whose voice is free is stopped
    // and forgotten; each other follows its object (one that has left is no
    // longer followed, and stays where it was last seen), and takes the
    // falloff's volume and pan.
    void update(const Ears& ears, const Locate& locate);

    // Every sound stops following its object and stays where it was last
    // heard, as when the objects are destroyed.
    void forget_objects();
    // The objects were numbered anew: each followed object is followed under
    // `renumbered(its old number)`, no_object for one that has none.
    void renumber(const std::function<sim::ObjectId(sim::ObjectId)>& renumbered);

    // The serial of the last sound kept.
    [[nodiscard]] std::uint32_t last_serial() const { return serial_; }

private:
    struct Entry {
        sim::ObjectId follow{};
        Point point{};
        std::int32_t volume = 0;
        std::uint32_t serial = 0;
        std::int32_t handle = 0;  // the voice pool's, 0 when empty
    };

    [[nodiscard]] Entry& entry(std::uint32_t serial) { return entries_.at(serial % FOLLOWED_COUNT); }

    [[nodiscard]] const Entry& entry(std::uint32_t serial) const { return entries_.at(serial % FOLLOWED_COUNT); }

    VoicePool* pool_;
    std::array<Entry, FOLLOWED_COUNT> entries_{};
    std::uint32_t serial_ = 0;
};

// The volume a falloff leaves, as (volume * falloff) >> 16 on 64 bits.
[[nodiscard]] std::int32_t scaled_volume(std::int32_t falloff, std::int32_t volume);

}  // namespace wh::audio::classic

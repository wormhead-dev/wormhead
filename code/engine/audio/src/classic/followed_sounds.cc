// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/audio/classic/followed_sounds.hh>

#include <cstddef>
#include <cstdint>
#include <optional>

namespace wh::audio::classic {

std::int32_t scaled_volume(std::int32_t falloff, std::int32_t volume) {
    return static_cast<std::int32_t>(
        static_cast<std::uint32_t>(static_cast<std::uint64_t>(static_cast<std::int64_t>(falloff) * volume) >> 16U));
}

// The sound starts tracked, and is kept with the next serial whose entry's
// voice is gone.
std::uint32_t FollowedSounds::play(PlayRequest request, Point point, sim::ObjectId follow, const Ears& ears) {
    const std::int32_t volume = request.volume > UNIT_VOLUME ? UNIT_VOLUME : request.volume;
    const Hearing heard = hear(ears.camera, point, ears.display_width, ears.stereo);
    request.pitch = UNIT_VOLUME;
    request.volume = scaled_volume(heard.volume, volume);
    request.pan = heard.pan;
    const std::int32_t handle = pool_->play_tracked(request);
    if (handle == 0) {
        return 0;
    }

    // The next entry whose voice is gone; one is always free, because every
    // kept entry holds one of the pool's 64 handles and this one is new.
    do {
        ++serial_;
    } while (entry(serial_).handle != 0);
    entry(serial_) = Entry{.follow = follow, .point = point, .volume = volume, .serial = serial_, .handle = handle};
    return serial_;
}

bool FollowedSounds::stop(std::uint32_t serial) {
    Entry& kept = entry(serial);
    if (kept.serial != serial || kept.handle == 0) {
        return false;
    }

    static_cast<void>(pool_->stop(kept.handle));
    kept.handle = 0;
    kept.follow = sim::NO_OBJECT;
    return true;
}

bool FollowedSounds::is_free(std::uint32_t serial) const {
    const Entry& kept = entry(serial);
    return kept.serial != serial || kept.handle == 0;
}

bool FollowedSounds::set_volume(std::uint32_t serial, std::int32_t volume) {
    Entry& kept = entry(serial);
    if (kept.serial != serial || kept.handle == 0) {
        return false;
    }

    kept.volume = volume;
    return true;
}

void FollowedSounds::forget_objects() {
    for (Entry& kept : entries_) {
        kept.follow = sim::NO_OBJECT;
    }
}

void FollowedSounds::renumber(const std::function<sim::ObjectId(sim::ObjectId)>& renumbered) {
    for (Entry& kept : entries_) {
        if (kept.follow != sim::NO_OBJECT) {
            kept.follow = renumbered(kept.follow);
        }
    }
}

// Each kept sound follows its object and takes the falloff's level.
void FollowedSounds::update(const Ears& ears, const Locate& locate) {
    for (Entry& kept : entries_) {
        if (kept.handle == 0) {
            continue;
        }

        if (pool_->is_free(kept.handle)) {
            static_cast<void>(pool_->stop(kept.handle));
            kept.handle = 0;
            kept.follow = sim::NO_OBJECT;
            continue;
        }

        if (kept.follow != sim::NO_OBJECT) {
            // The object is gone; the sound stays where it was last heard.
            if (const std::optional<Point> now = locate(kept.follow)) {
                kept.point = *now;
            } else {
                kept.follow = sim::NO_OBJECT;
            }
        }

        const Hearing heard = hear(ears.camera, kept.point, ears.display_width, ears.stereo);
        static_cast<void>(pool_->set_volume(kept.handle, scaled_volume(heard.volume, kept.volume)));
        static_cast<void>(pool_->set_pan(kept.handle, heard.pan));
    }
}

}  // namespace wh::audio::classic

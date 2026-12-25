// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/audio/classic/voice_pool.hh>

#include <wh/math/fixed.hh>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>

namespace wh::audio::classic {

namespace {

// WA.exe's millibels for volume >> 10: 1000 * log2(i / 64), ten decibels
// for each halving, so 1/64 is -60 dB, and nothing is -100 dB.
constexpr std::array<std::int16_t, 65> MILLIBEL_TABLE{
    -10000, -6000, -5000, -4415, -4000, -3678, -3415, -3192, -3000, -2830, -2678, -2540, -2415,
    -2299,  -2192, -2093, -2000, -1912, -1830, -1752, -1678, -1607, -1540, -1476, -1415, -1356,
    -1299,  -1245, -1192, -1142, -1093, -1045, -1000, -955,  -912,  -870,  -830,  -790,  -752,
    -714,   -678,  -642,  -607,  -573,  -540,  -508,  -476,  -445,  -415,  -385,  -356,  -327,
    -299,   -272,  -245,  -218,  -192,  -167,  -142,  -117,  -93,   -69,   -45,   -22,   0};
constexpr unsigned TABLE_SHIFT = 10;
constexpr std::uint32_t TABLE_TOP = 64;

constexpr std::int32_t LAST_SAMPLE = 499;
constexpr std::int32_t HIGHEST_RATE = 200000;  // the rate scale's cap
constexpr std::uint32_t LOWEST_FREQUENCY = 100;  // DSBFREQUENCY_MIN

// The game's 16.16 multiply: bits 16..47 of the signed product, which is
// Fixed's product.
std::int32_t multiply_fixed(std::int32_t a, std::int32_t b) {
    return (math::Fixed::from_raw(a) * math::Fixed::from_raw(b)).raw();
}

// What IDirectSoundBuffer::SetFrequency takes: the request when it is
// 100-200000 Hz, the sample's own rate for 0 (DSBFREQUENCY_ORIGINAL); it
// refuses anything else, and the buffer plays on as it did.
std::optional<std::uint32_t> accepted_frequency(std::int32_t requested, std::uint32_t original) {
    if (requested == 0) {
        return original;
    }

    const auto rate = static_cast<std::uint32_t>(requested);
    if (rate < LOWEST_FREQUENCY || rate > static_cast<std::uint32_t>(HIGHEST_RATE)) {
        return std::nullopt;
    }

    return rate;
}

}  // namespace

std::int32_t volume_millibels(std::int32_t volume) {
    const auto index = static_cast<std::uint32_t>(std::clamp(volume, 0, UNIT_VOLUME)) >> TABLE_SHIFT;
    return MILLIBEL_TABLE.at(index);
}

std::int32_t pan_millibels(std::int32_t pan) {
    const std::int32_t clamped = std::clamp(pan, -UNIT_VOLUME, UNIT_VOLUME);
    const std::int32_t size = clamped < 0 ? -clamped : clamped;
    const std::int32_t value = MILLIBEL_TABLE.at(TABLE_TOP - (static_cast<std::uint32_t>(size) >> TABLE_SHIFT));
    return pan > 0 ? -value : value;
}

VoicePool::VoicePool(const VoicePool& other, const SoundBank& bank, VoiceSink& sink)
    : bank_(&bank)
    , sink_(&sink)
    , slots_(other.slots_)
    , handle_slot_(other.handle_slot_)
    , free_handles_(other.free_handles_)
    , used_handles_(other.used_handles_)
    , master_volume_(other.master_volume_)
    , rate_divisor_(other.rate_divisor_)
    , rate_multiplier_(other.rate_multiplier_) {}

VoicePool::VoicePool(const SoundBank& bank, VoiceSink& sink) : bank_(&bank), sink_(&sink) {
    // Handles 0-63 stacked in order, so the first taken is the last.
    handle_slot_.fill(-1);

    for (std::int32_t handle = 0; handle < HANDLE_COUNT; ++handle) {
        free_handles_.push_back(handle);
    }
}

bool VoicePool::play_untracked(PlayRequest request) {
    request.loop = false;
    return play(request) >= 0;
}

std::int32_t VoicePool::play_tracked(const PlayRequest& request) {
    if (free_handles_.empty()) {
        return 0;
    }

    const std::int32_t selected = play(request);
    if (selected < 0) {
        return 0;
    }

    const std::int32_t handle = free_handles_.back();
    free_handles_.pop_back();
    used_handles_.push_back(handle);
    handle_slot_.at(static_cast<std::size_t>(handle)) = selected;
    slots_.at(static_cast<std::size_t>(selected)).handle = handle;
    return handle + 1;
}

// The slot the sound plays in, or -1.
std::int32_t VoicePool::play(const PlayRequest& request) {
    if (master_volume_ == 0 || request.sample < 1 || request.sample > LAST_SAMPLE) {
        return -1;
    }

    const Pcm* pcm = bank_->pcm(request.sample);
    if (pcm == nullptr) {
        return -1;
    }

    const std::int32_t selected = select_slot(request.priority);
    if (selected < 0) {
        return -1;
    }

    Slot& slot = slots_.at(static_cast<std::size_t>(selected));
    const std::int32_t pan = std::clamp(request.pan, -UNIT_VOLUME, UNIT_VOLUME);
    const std::int32_t volume = std::clamp(request.volume, 0, UNIT_VOLUME);
    slot.priority = request.priority;
    slot.base_rate = multiply_fixed(static_cast<std::int32_t>(pcm->rate), request.pitch);
    slot.full_volume = request.full_volume;
    slot.handle = -1;
    // WA.exe starts every sound at three quarters of its volume.
    slot.volume = 3 * volume / 4;
    slot.original_rate = pcm->rate;
    slot.rate = accepted_frequency(scaled_rate(slot.base_rate), pcm->rate).value_or(pcm->rate);
    slot.voice = sink_->start({.sample = request.sample,
                               .loop = request.loop,
                               .rate = slot.rate,
                               .level = volume_millibels(heard_volume(slot)),
                               .pan = pan_millibels(pan)});
    return selected;
}

// The first empty slot, else the last of the quietest priority when it is
// not above `priority`, its sound stopped and its handle left without a
// slot.
std::int32_t VoicePool::select_slot(std::int32_t priority) {
    std::int32_t selected = -1;
    std::int32_t lowest = 0;

    for (std::size_t index = 0; index < slots_.size(); ++index) {
        const Slot& slot = slots_.at(index);
        if (slot.voice == NO_VOICE) {
            return static_cast<std::int32_t>(index);
        }

        if (selected < 0 || slot.priority <= lowest) {
            lowest = slot.priority;
            selected = static_cast<std::int32_t>(index);
        }
    }

    if (lowest > priority) {
        return -1;
    }

    Slot& stolen = slots_.at(static_cast<std::size_t>(selected));
    if (stolen.handle >= 0) {
        handle_slot_.at(static_cast<std::size_t>(stolen.handle)) = -1;
    }

    sink_->stop(stolen.voice);
    stolen.voice = NO_VOICE;
    return selected;
}

// The base rate times the scale, on 64 bits, capped at 200000 by a signed
// compare.
std::int32_t VoicePool::scaled_rate(std::int32_t base_rate) const {
    const std::int64_t scaled = static_cast<std::int64_t>(base_rate) * rate_multiplier_ / rate_divisor_;
    const auto rate = static_cast<std::int32_t>(static_cast<std::uint32_t>(scaled));
    return rate > HIGHEST_RATE ? HIGHEST_RATE : rate;
}

std::int32_t VoicePool::heard_volume(const Slot& slot) const {
    return slot.full_volume ? slot.volume : multiply_fixed(slot.volume, master_volume_);
}

// A tracked slot's handle is left without a slot.
void VoicePool::free_slot(Slot& slot) {
    if (slot.handle >= 0) {
        handle_slot_.at(static_cast<std::size_t>(slot.handle)) = -1;
    }

    sink_->stop(slot.voice);
    slot.voice = NO_VOICE;
    slot.base_rate = 0;
    slot.priority = -1;
    slot.handle = -1;
}

std::int32_t VoicePool::slot_of(std::int32_t handle) const {
    const auto logical = static_cast<std::uint32_t>(handle) - 1;
    return logical < HANDLE_COUNT ? handle_slot_.at(logical) : -1;
}

bool VoicePool::is_free(std::int32_t handle) const {
    if (static_cast<std::uint32_t>(handle) - 1 >= HANDLE_COUNT) {
        return false;
    }

    const std::int32_t slot = slot_of(handle);
    return slot < 0 || !sink_->playing(slots_.at(static_cast<std::size_t>(slot)).voice);
}

bool VoicePool::stop(std::int32_t handle) {
    const auto logical = static_cast<std::uint32_t>(handle) - 1;
    if (logical >= HANDLE_COUNT) {
        return false;
    }

    if (const std::int32_t slot = slot_of(handle); slot >= 0) {
        free_slot(slots_.at(static_cast<std::size_t>(slot)));
    }

    const auto used = std::ranges::find(used_handles_, static_cast<std::int32_t>(logical));
    if (used == used_handles_.end()) {
        return false;
    }

    // WA.exe moves the last used handle into the gap.
    *used = used_handles_.back();
    used_handles_.pop_back();
    free_handles_.push_back(static_cast<std::int32_t>(logical));
    return true;
}

bool VoicePool::set_pan(std::int32_t handle, std::int32_t pan) {
    const std::int32_t slot = slot_of(handle);
    if (slot < 0) {
        return false;
    }

    sink_->set_pan(slots_.at(static_cast<std::size_t>(slot)).voice,
                   pan_millibels(std::clamp(pan, -UNIT_VOLUME, UNIT_VOLUME)));
    return true;
}

bool VoicePool::set_volume(std::int32_t handle, std::int32_t volume) {
    const std::int32_t found = slot_of(handle);
    if (found < 0) {
        return false;
    }

    Slot& slot = slots_.at(static_cast<std::size_t>(found));
    slot.volume = std::clamp(volume, 0, UNIT_VOLUME);
    sink_->set_level(slot.voice, volume_millibels(heard_volume(slot)));
    return true;
}

void VoicePool::set_master_volume(std::int32_t volume) {
    const std::int32_t clamped = std::clamp(volume, 0, UNIT_VOLUME);
    if (clamped == master_volume_) {
        return;
    }

    master_volume_ = clamped;

    for (const Slot& slot : slots_) {
        if (slot.voice != NO_VOICE && !slot.full_volume) {
            sink_->set_level(slot.voice, volume_millibels(heard_volume(slot)));
        }
    }
}

void VoicePool::set_rate_scale(std::int32_t divisor, std::int32_t multiplier) {
    if (divisor == rate_divisor_ && multiplier == rate_multiplier_) {
        return;
    }

    rate_divisor_ = divisor;
    rate_multiplier_ = multiplier;

    for (Slot& slot : slots_) {
        if (slot.voice == NO_VOICE || !sink_->playing(slot.voice)) {
            continue;
        }

        // A refused rate leaves the voice as it was, and nothing is asked of
        // the sink.
        const auto accepted = accepted_frequency(scaled_rate(slot.base_rate), slot.original_rate);
        if (!accepted) {
            continue;
        }

        slot.rate = *accepted;
        sink_->set_rate(slot.voice, slot.rate);
    }
}

void VoicePool::release_finished() {
    for (Slot& slot : slots_) {
        if (slot.voice != NO_VOICE && !sink_->playing(slot.voice) && slot.handle < 0) {
            free_slot(slot);
            slot.volume = 0;
        }
    }
}

void VoicePool::release_all() {
    for (Slot& slot : slots_) {
        if (slot.voice != NO_VOICE) {
            free_slot(slot);
        }
    }
}

std::int32_t VoicePool::release_untracked_playing() {
    std::int32_t released = 0;

    for (Slot& slot : slots_) {
        if (slot.voice != NO_VOICE && sink_->playing(slot.voice) && slot.handle < 0) {
            free_slot(slot);
            slot.volume = 0;
            ++released;
        }
    }

    return released;
}

}  // namespace wh::audio::classic

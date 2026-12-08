// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/audio/mixer/levels.hh>

#include <algorithm>
#include <array>
#include <cstdint>

namespace wh::audio {

namespace {

// 10^(-x / 2000) for an attenuation x of 0..10000 millibels, split as
// x = 2000 * tens + 50 * steps + rest: each factor in 2.30 fixed point,
// round(2^30 * 10^-tens), round(2^30 * 10^(-steps / 40)) and
// round(2^30 * 10^(-rest / 2000)).
constexpr std::array<std::uint64_t, 6> TENS_FACTOR{1073741824, 107374182, 10737418, 1073742, 107374, 10737};
constexpr std::array<std::uint64_t, 40> STEPS_FACTOR{
    1073741824, 1013677647, 956973408, 903441154, 852903448, 805192776, 760150998, 717628817, 677485290, 639587356,
    603809400,  570032831,  538145694, 508042296, 479622855, 452793173, 427464319, 403552340, 380977976, 359666402,
    339546978,  320553018,  302621563, 285693178, 269711752, 254624313, 240380852, 226934158, 214239660, 202255281,
    190941298,  180260209,  170176611, 160657080, 151670064, 143185773, 135176087, 127614455, 120475814, 113736503};
constexpr std::array<std::uint64_t, 50> REST_FACTOR{
    1073741824, 1072506344, 1071272286, 1070039648, 1068808428, 1067578625, 1066350237, 1065123263, 1063897700,
    1062673547, 1061450803, 1060229466, 1059009534, 1057791006, 1056573880, 1055358154, 1054143827, 1052930897,
    1051719364, 1050509224, 1049300476, 1048093119, 1046887152, 1045682572, 1044479378, 1043277569, 1042077142,
    1040878097, 1039680432, 1038484144, 1037289233, 1036095697, 1034903534, 1033712743, 1032523322, 1031335269,
    1030148584, 1028963264, 1027779308, 1026596714, 1025415481, 1024235607, 1023057091, 1021879931, 1020704125,
    1019529672, 1018356571, 1017184819, 1016014416, 1014845359};

constexpr std::int32_t MILLIBELS_PER_TEN = 2000;
constexpr std::int32_t MILLIBELS_PER_STEP = 50;
constexpr unsigned FRACTION_BITS = 30;
constexpr unsigned GAIN_BITS = 15;

}  // namespace

std::int32_t linear_gain(std::int32_t millibels) {
    if (millibels <= SILENT_MILLIBELS) {
        return 0;
    }

    if (millibels >= FULL_MILLIBELS) {
        return UNITY_GAIN;
    }

    const std::int32_t attenuation = -millibels;
    const auto tens = static_cast<std::size_t>(attenuation / MILLIBELS_PER_TEN);
    const std::int32_t below_ten = attenuation % MILLIBELS_PER_TEN;
    const auto steps = static_cast<std::size_t>(below_ten / MILLIBELS_PER_STEP);
    const auto rest = static_cast<std::size_t>(below_ten % MILLIBELS_PER_STEP);
    std::uint64_t value = (TENS_FACTOR.at(tens) * STEPS_FACTOR.at(steps)) >> FRACTION_BITS;
    value = (value * REST_FACTOR.at(rest)) >> FRACTION_BITS;
    constexpr unsigned SHIFT = FRACTION_BITS - GAIN_BITS;
    return static_cast<std::int32_t>((value + (std::uint64_t{1} << (SHIFT - 1))) >> SHIFT);
}

StereoGain stereo_gain(std::int32_t level, std::int32_t pan) {
    const std::int32_t clamped_level = std::clamp(level, SILENT_MILLIBELS, FULL_MILLIBELS);
    const std::int32_t clamped_pan = std::clamp(pan, -PAN_LIMIT_MILLIBELS, PAN_LIMIT_MILLIBELS);
    return {.left = linear_gain(clamped_level - std::max(clamped_pan, 0)),
            .right = linear_gain(clamped_level - std::max(-clamped_pan, 0))};
}

}  // namespace wh::audio

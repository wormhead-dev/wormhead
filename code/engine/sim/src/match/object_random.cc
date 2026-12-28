// SPDX-License-Identifier: GPL-3.0-or-later
#include <match/object_random.hh>

#include <match/draws.hh>
#include <match/registry.hh>

#include <wh/math/random.hh>
#include <wh/sim/checksum/sync_hash.hh>
#include <wh/sim/state/round_gate.hh>

#include <cstddef>
#include <utility>

namespace wh::sim {

namespace {

// Numbers that follow each other in a generator, or that lie one apart, start
// sequences that have nothing in common: the generator's next number is the
// last one's times a constant plus another, so two objects given neighbouring
// numbers would otherwise repeat each other's draws.
std::uint32_t mixed(std::uint32_t value) {
    constexpr int ROUNDS = 3;
    constexpr std::uint32_t HALF_WORD = 16;
    for (int round = 0; round < ROUNDS; ++round) {
        value = (value ^ (value >> HALF_WORD)) * math::LCG_MULTIPLIER;
    }

    return value ^ (value >> HALF_WORD);
}

}  // namespace

void give_objects_random(MatchState& match) {
    math::MatchRandom generator(match.data.random.match_random);
    std::uint32_t seed = generator.next(match.data.frame.frame);
    match.data.random.match_random = generator.state();
    match.objects.visit([&](ObjectId id) { match.objects.at(id).random = mixed(seed++); });
}

ObjectId add_object(MatchState& match, ObjectId owner, Kind kind) {
    const ObjectId id = match.objects.add(owner, std::move(kind));
    if (match.handled_object != NO_OBJECT && match.objects.at(match.handled_object).random) {
        match.objects.at(id).random = mixed(draw_match_random(match));
    }

    return id;
}

ObjectId object_of_team(const MatchState& match, std::int32_t team) {
    const ObjectId object = find_team(match.objects, team);
    return object != NO_OBJECT ? object : match.handled_object;
}

ObjectRandom snapshot_object_random(const MatchState& match) {
    ObjectRandom saved;
    if (rounds_gated(match)) {
        match.objects.visit([&](ObjectId id) { saved.push_back(match.objects.at(id).random); });
    }

    return saved;
}

void restore_object_random(MatchState& match, std::span<const std::optional<std::uint32_t>> saved) {
    std::size_t next = 0;
    match.objects.visit([&](ObjectId id) {
        if (next < saved.size()) {
            match.objects.at(id).random = saved[next++];
        }
    });
}

std::uint32_t object_random_checksum(std::span<const std::optional<std::uint32_t>> saved) {
    constexpr std::uint32_t BYTE_BITS = 8;
    constexpr std::uint32_t WORD_BITS = 32;
    std::vector<std::uint8_t> bytes;
    bytes.reserve(saved.size() * (1 + WORD_BITS / BYTE_BITS));
    for (const std::optional<std::uint32_t>& own : saved) {
        bytes.push_back(own ? 1 : 0);
        for (std::uint32_t shift = 0; shift < WORD_BITS; shift += BYTE_BITS) {
            bytes.push_back(static_cast<std::uint8_t>(own.value_or(0) >> shift));
        }
    }

    return hash_bytes(bytes);
}

}  // namespace wh::sim

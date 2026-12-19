// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/renderer/match_view/effects/render_particles.hh>

#include <wh/ids/sound_ids.hh>

#include <algorithm>
#include <cstdint>
#include <utility>
#include <variant>

namespace wh::renderer::match_view {

namespace {

// The match seed's fixed mix: the generator's start is the seed's bits
// crossed with these.
constexpr std::uint32_t SEED_MIX = 0x52454E44U;

// 256ths of a pixel.
constexpr std::int32_t PIXEL = 256;

// How fast each kind falls, in 256ths of a pixel a step each step, and how
// much of their speed dust keeps each step, in 16ths.
constexpr std::int32_t EMBER_FALL = 6;
constexpr std::int32_t DUST_FALL = 1;
constexpr std::int32_t DROP_FALL = 40;
constexpr std::int32_t DUST_KEPT = 15;

// An explosion's embers and dust: by its strength, as many and as fast.
constexpr std::int32_t LEAST_EMBERS = 3;
constexpr std::int32_t MOST_EMBERS = 20;
constexpr std::int32_t STRENGTH_PER_EMBER = 4;
constexpr std::int32_t LEAST_DUST = 2;
constexpr std::int32_t MOST_DUST = 10;
constexpr std::int32_t STRENGTH_PER_DUST = 6;
constexpr std::int32_t SPEED_PER_STRENGTH = 24;
constexpr std::int32_t LEAST_SPEED = 256;
constexpr std::int32_t MOST_SPEED = 1536;
// The strength and the crater's radius taken, at most.
constexpr std::int32_t MOST_STRENGTH = 4096;
constexpr std::int32_t MOST_CRATER = 1024;

// A fire sends an ember up one step in this many.
constexpr std::uint32_t FIRE_EMBER_CHANCE = 12;

// A colour `share` 256ths of the way from `old` to `young`.
assets::Rgb mixed(const assets::Rgb& old, const assets::Rgb& young, std::int32_t share) {
    constexpr std::int32_t WHOLE = 256;
    const auto channel = [share](std::uint8_t from, std::uint8_t to) {
        return static_cast<std::uint8_t>(from + (((to - from) * share) / WHOLE));
    };
    return {.red = channel(old.red, young.red),
            .green = channel(old.green, young.green),
            .blue = channel(old.blue, young.blue)};
}

}  // namespace

RenderParticles::RenderParticles(std::uint32_t match_seed) : seed_(match_seed), state_(match_seed ^ SEED_MIX) {}

std::uint32_t RenderParticles::next() {
    // A splitmix-style step: an odd constant added, the bits stirred.
    constexpr std::uint32_t GOLDEN = 0x9E3779B9U;
    constexpr std::uint32_t FIRST_STIR = 0x85EBCA6BU;
    constexpr std::uint32_t SECOND_STIR = 0xC2B2AE35U;
    constexpr std::uint32_t FIRST_SHIFT = 16;
    constexpr std::uint32_t SECOND_SHIFT = 13;
    state_ += GOLDEN;
    std::uint32_t bits = state_;
    bits = (bits ^ (bits >> FIRST_SHIFT)) * FIRST_STIR;
    bits = (bits ^ (bits >> SECOND_SHIFT)) * SECOND_STIR;
    return bits ^ (bits >> FIRST_SHIFT);
}

std::int32_t RenderParticles::between(std::int32_t least, std::int32_t most) {
    const auto span = static_cast<std::uint32_t>(most - least) + 1;
    return least + static_cast<std::int32_t>(next() % span);
}

void RenderParticles::on_event(const sim::MatchEvent& event) {
    if (const auto* blast = std::get_if<sim::ExplosionEffects>(&event)) {
        blasts_.push_back(*blast);
    } else if (const auto* queued = std::get_if<sim::SoundQueued>(&event)) {
        const auto* sample = std::get_if<ids::EffectSample>(&queued->sound);
        const bool placed = queued->source.from == sim::Heard::POINT || queued->source.from == sim::Heard::OBJECT;
        if (sample != nullptr && *sample == ids::EffectSample::SPLASH && placed) {
            splashes_.push_back(
                Splash{.x = queued->source.x,
                       .y = queued->source.y,
                       .object = queued->source.from == sim::Heard::OBJECT ? queued->source.object : sim::NO_OBJECT});
        }
    }
}

void RenderParticles::add(const Moving& moving) {
    if (moving_.size() >= MOST_SCENE_PARTICLES) {
        moving_.erase(moving_.begin());
    }

    moving_.push_back(moving);
}

void RenderParticles::thrown(const sim::ExplosionEffects& blast) {
    const std::int32_t strength = std::clamp(blast.blast.strength, 0, MOST_STRENGTH);
    const std::int32_t speed = std::clamp(strength * SPEED_PER_STRENGTH, LEAST_SPEED, MOST_SPEED);
    const std::int32_t x = blast.blast.x.whole() * PIXEL;
    const std::int32_t y = blast.blast.y.whole() * PIXEL;
    const std::int32_t embers = std::clamp(strength / STRENGTH_PER_EMBER, LEAST_EMBERS, MOST_EMBERS);
    for (std::int32_t ember = 0; ember < embers; ++ember) {
        constexpr std::int32_t LEAST_LIFE = 20;
        constexpr std::int32_t MOST_LIFE = 45;
        const std::int32_t life = between(LEAST_LIFE, MOST_LIFE);
        const std::int32_t speed_x = between(-speed, speed);
        const std::int32_t speed_y = -between(speed / 4, speed);
        const std::int32_t radius = next() % 4 == 0 ? 2 : 1;
        add(Moving{.kind = Kind::EMBER,
                   .x = x,
                   .y = y,
                   .speed_x = speed_x,
                   .speed_y = speed_y,
                   .radius = radius,
                   .left = life,
                   .life = life});
    }

    // The dust over the crater, slow and drifting up.
    const std::int32_t spread = std::clamp(blast.crater_radius, 1, MOST_CRATER) * (PIXEL / 2);
    const std::int32_t dust = std::clamp(strength / STRENGTH_PER_DUST, LEAST_DUST, MOST_DUST);
    for (std::int32_t puff = 0; puff < dust; ++puff) {
        constexpr std::int32_t LEAST_LIFE = 40;
        constexpr std::int32_t MOST_LIFE = 80;
        constexpr std::int32_t LEAST_RADIUS = 2;
        constexpr std::int32_t MOST_RADIUS = 4;
        const std::int32_t life = between(LEAST_LIFE, MOST_LIFE);
        const std::int32_t from_x = x + between(-spread, spread);
        const std::int32_t from_y = y + between(-spread, spread);
        const std::int32_t speed_x = between(-speed / 3, speed / 3);
        const std::int32_t speed_y = -between(0, speed / 3);
        const std::int32_t radius = between(LEAST_RADIUS, MOST_RADIUS);
        add(Moving{.kind = Kind::DUST,
                   .x = from_x,
                   .y = from_y,
                   .speed_x = speed_x,
                   .speed_y = speed_y,
                   .radius = radius,
                   .left = life,
                   .life = life});
    }
}

void RenderParticles::splashed(const Splash& splash, std::int32_t water_line) {
    constexpr std::int32_t LEAST_DROPS = 8;
    constexpr std::int32_t MOST_DROPS = 14;
    constexpr std::int32_t SPREAD = 4 * PIXEL;
    constexpr std::int32_t SIDEWAYS = 320;
    constexpr std::int32_t LEAST_RISE = 320;
    constexpr std::int32_t MOST_RISE = 900;
    constexpr std::int32_t LEAST_LIFE = 25;
    constexpr std::int32_t MOST_LIFE = 50;
    // From the surface, or from where it was heard if that is above it.
    const std::int32_t x = splash.x.whole() * PIXEL;
    const std::int32_t y = std::min(splash.y.whole(), water_line) * PIXEL;
    const std::int32_t drops = between(LEAST_DROPS, MOST_DROPS);
    for (std::int32_t drop = 0; drop < drops; ++drop) {
        const std::int32_t rolled_life = between(LEAST_LIFE, MOST_LIFE);
        const std::int32_t from_x = x + between(-SPREAD, SPREAD);
        const std::int32_t speed_x = between(-SIDEWAYS, SIDEWAYS);
        const std::int32_t speed_y = -between(LEAST_RISE, MOST_RISE);
        const std::int32_t radius = next() % 3 == 0 ? 2 : 1;
        // After n steps the drop has travelled n * speed_y plus gravity
        // for 0 + ... + (n - 1) steps. A cue above the surface needs extra
        // time after the drop returns to its starting height.
        const std::int64_t depth = std::int64_t{water_line} * PIXEL - y;
        std::int32_t life = rolled_life;
        while (std::int64_t{life} * (speed_y + (DROP_FALL / 2) * (life - 1)) < depth) {
            ++life;
        }
        add(Moving{.kind = Kind::DROP,
                   .x = from_x,
                   .y = y,
                   .speed_x = speed_x,
                   .speed_y = speed_y,
                   .radius = radius,
                   .left = life,
                   .life = life});
    }
}

void RenderParticles::after_step(const sim::MatchState& match) {
    const std::int32_t water_line = match.data.frame.water_level;

    for (Moving& moving : moving_) {
        moving.x += moving.speed_x;
        moving.y += moving.speed_y;

        if (moving.kind == Kind::DUST) {
            moving.speed_y += DUST_FALL;
            moving.speed_x = (moving.speed_x * DUST_KEPT) / 16;
            moving.speed_y = (moving.speed_y * DUST_KEPT) / 16;
        } else {
            moving.speed_y += moving.kind == Kind::EMBER ? EMBER_FALL : DROP_FALL;
        }

        --moving.left;
    }

    std::erase_if(moving_, [water_line](const Moving& moving) {
        const bool sunk = moving.kind == Kind::DROP && moving.speed_y > 0 && moving.y >= water_line * PIXEL;
        return moving.left <= 0 || sunk;
    });

    for (const sim::ExplosionEffects& blast : std::exchange(blasts_, {})) {
        thrown(blast);
    }

    const auto splashed_object_still_afloat = [&match](sim::ObjectId id) {
        if (id == sim::NO_OBJECT) {
            return true;
        }

        const auto* node = match.objects.find(id);
        if (node == nullptr || node->removed) {
            return false;
        }

        return std::visit(
            [](const auto& object) -> bool {
                if constexpr (requires { object.entity.block.drowned; }) {
                    return object.entity.block.drowned != 0;
                } else {
                    return false;
                }
            },
            node->kind);
    };

    for (const Splash& splash : std::exchange(splashes_, {})) {
        if (splashed_object_still_afloat(splash.object)) {
            splashed(splash, water_line);
        }
    }

    for (const auto& node : match.objects) {
        const auto* fire = std::get_if<sim::Fire>(&node.kind);
        if (node.removed || fire == nullptr || next() % FIRE_EMBER_CHANCE != 0) {
            continue;
        }

        constexpr std::int32_t SIDEWAYS = 48;
        constexpr std::int32_t LEAST_RISE = 96;
        constexpr std::int32_t MOST_RISE = 320;
        constexpr std::int32_t LEAST_LIFE = 15;
        constexpr std::int32_t MOST_LIFE = 35;
        const std::int32_t life = between(LEAST_LIFE, MOST_LIFE);
        const std::int32_t speed_x = between(-SIDEWAYS, SIDEWAYS);
        const std::int32_t speed_y = -between(LEAST_RISE, MOST_RISE);
        add(Moving{.kind = Kind::EMBER,
                   .x = fire->block.x.whole() * PIXEL,
                   .y = fire->block.y.whole() * PIXEL,
                   .speed_x = speed_x,
                   .speed_y = speed_y,
                   .radius = 1,
                   .left = life,
                   .life = life});
    }
}

std::vector<SceneParticle> RenderParticles::particles(math::Fixed between_steps) const {
    constexpr std::int32_t WHOLE = 256;
    constexpr std::int64_t STEP = 65536;
    constexpr std::int32_t SIXTEENTH = PIXEL / 16;
    constexpr assets::Rgb EMBER_YOUNG{.red = 255, .green = 224, .blue = 128};
    constexpr assets::Rgb EMBER_OLD{.red = 255, .green = 80, .blue = 24};
    constexpr assets::Rgb DUST_COLOUR{.red = 138, .green = 120, .blue = 100};
    constexpr std::uint32_t DUST_STRENGTH = 112;
    constexpr assets::Rgb DROP_COLOUR{.red = 196, .green = 224, .blue = 255};
    constexpr std::uint32_t DROP_STRENGTH = 208;
    const std::int64_t part = std::clamp<std::int64_t>(between_steps.raw(), 0, STEP);
    std::vector<SceneParticle> shown;
    shown.reserve(moving_.size());

    for (const Moving& moving : moving_) {
        const auto x = static_cast<std::int32_t>((moving.x + ((moving.speed_x * part) / STEP)) / SIXTEENTH);
        const auto y = static_cast<std::int32_t>((moving.y + ((moving.speed_y * part) / STEP)) / SIXTEENTH);
        const std::int32_t share = (moving.left * WHOLE) / moving.life;
        SceneParticle particle{.x = x, .y = y, .radius = moving.radius};

        if (moving.kind == Kind::EMBER) {
            particle.colour = mixed(EMBER_OLD, EMBER_YOUNG, share);
            particle.strength = static_cast<std::uint32_t>(std::min(share * 2, WHOLE));
            particle.glows = true;
        } else if (moving.kind == Kind::DUST) {
            particle.colour = DUST_COLOUR;
            particle.strength = (DUST_STRENGTH * static_cast<std::uint32_t>(share)) / WHOLE;
        } else {
            particle.colour = DROP_COLOUR;
            particle.strength = DROP_STRENGTH;
        }

        shown.push_back(particle);
    }

    return shown;
}

void RenderParticles::clear() {
    moving_.clear();
    blasts_.clear();
    splashes_.clear();
    state_ = seed_ ^ SEED_MIX;
}

}  // namespace wh::renderer::match_view

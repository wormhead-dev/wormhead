// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/renderer/match_view/effects/effects.hh>

#include <wh/ids/sprite_ids.hh>
#include <wh/math/fixed.hh>
#include <wh/math/wrapping.hh>

#include <type_traits>
#include <utility>

namespace wh::renderer::match_view {

namespace {

using math::Fixed;
using math::wrapping_abs;
using math::wrapping_add;
using math::wrapping_mul;
using math::wrapping_sub;

constexpr std::uint32_t WHOLE_PART = 0xFFFF0000;
constexpr std::uint32_t LOW_WORD = 0xFFFF;
constexpr std::int32_t JITTER_CENTRE = 0x8000;
constexpr std::int32_t BUBBLE_PHASE_STEP = 0x189;

// The live counts each kind's spawner stops at.
constexpr std::int32_t MOST_BUBBLES = 96;
constexpr std::int32_t MOST_EMBERS = 24;
constexpr std::int32_t MOST_PUFFS = 48;

// A 16.16 product: bits 16..47 of the signed product.
std::int32_t scaled(std::int32_t a, std::int32_t b) {
    return static_cast<std::int32_t>((static_cast<std::int64_t>(a) * b) >> Fixed::WHOLE_SHIFT);
}

// A position or an age moved on by the place between steps.
Fixed ahead(Fixed position, Fixed speed, std::int32_t between_steps) {
    return Fixed::from_raw(wrapping_add(scaled(speed.raw(), between_steps), position.raw()));
}

std::int32_t ahead(std::int32_t age, std::int32_t age_step, std::int32_t between_steps) {
    return wrapping_add(scaled(age_step, between_steps), age);
}

// An age's whole part has reached 1.0 (its high word compared signed with 1).
bool spent(std::int32_t age) {
    return static_cast<std::int32_t>(static_cast<std::uint32_t>(age) & WHOLE_PART) >= Fixed::ONE_RAW;
}

std::int32_t high_word(std::uint32_t value) { return static_cast<std::int32_t>(value >> Fixed::WHOLE_SHIFT); }

std::int32_t low_half(std::uint32_t value) { return static_cast<std::int32_t>(value & LOW_WORD); }

// The effects' generator: times 0x19660D, plus 0x3C6EF35F.
std::uint32_t next_random(std::uint32_t& random) {
    constexpr std::uint32_t MULTIPLIER = 1664525;
    constexpr std::uint32_t INCREMENT = 1013904223;
    random = (random * MULTIPLIER) + INCREMENT;
    return random;
}

// A speed nudged by a generator half-word about 0, then damped.
Fixed jittered(Fixed speed, std::int32_t half_word, std::int32_t damping) {
    return Fixed::from_raw(scaled(wrapping_sub(wrapping_add(half_word, speed.raw()), JITTER_CENTRE), damping));
}

}  // namespace

Bubble make_bubble(const BubbleStart& start) {
    constexpr std::int32_t RISE_PER_SIZE = 0x9999;
    constexpr std::int32_t LEAST_RISE = 0x6667;
    // Size 1 is bubble1.spr.
    constexpr std::uint32_t BEFORE_FIRST_SPRITE = std::uint32_t{std::to_underlying(ids::Sprite::BUBBLE1)} - 1U;
    return {.x = start.x,
            .y = start.y,
            .speed_x = start.speed_x,
            .speed_y = start.speed_y,
            .rise = Fixed::from_raw(wrapping_add(wrapping_mul(start.size, RISE_PER_SIZE), LEAST_RISE)),
            .phase = 0,
            .sprite = static_cast<std::uint32_t>(start.size) + BEFORE_FIRST_SPRITE};
}

Ember make_ember(const EmberStart& start) {
    constexpr std::int32_t TRAIL_PER_AGE = 15;
    return {.trail = 0,
            .trail_step = wrapping_mul(start.age_step, TRAIL_PER_AGE),
            .age = 0,
            .age_step = start.age_step,
            .sprite = start.sprite,
            .x = start.x,
            .y = start.y,
            .speed_x = start.speed_x,
            .speed_y = start.speed_y};
}

Puff make_puff(const PuffStart& start) {
    constexpr Fixed DAMPING = Fixed::from_raw(0xF333);
    constexpr Fixed LIFT = Fixed::from_raw(-0x2666);
    return {.key = start.key,
            .x = start.x,
            .y = start.y,
            .speed_x = start.speed_x,
            .speed_y = start.speed_y,
            .age = 0,
            .age_step = start.age_step,
            .sprite = start.sprite,
            .damping = DAMPING,
            .lift = LIFT};
}

bool step_bubble(Bubble& bubble, std::int32_t water_line, std::uint32_t& random) {
    constexpr std::int32_t LIFT_SHARE = 0x4CCC;  // 0.3
    constexpr std::int32_t DAMPING = 0xCCCC;     // 0.8
    bubble.x += bubble.speed_x;
    bubble.y += bubble.speed_y;
    const std::int32_t speed_y = wrapping_sub(bubble.speed_y.raw(), scaled(LIFT_SHARE, bubble.rise.raw()));
    const std::uint32_t drawn = next_random(random);
    bubble.speed_x = jittered(bubble.speed_x, high_word(drawn), DAMPING);
    bubble.speed_y = jittered(Fixed::from_raw(speed_y), low_half(drawn), DAMPING);

    // The y's high word, read signed.
    if (static_cast<std::int16_t>(bubble.y.whole()) <= water_line) {
        return false;
    }

    bubble.phase = wrapping_add(bubble.phase, BUBBLE_PHASE_STEP);
    return true;
}

EmberStepped step_ember(Ember& ember, const EffectsStep& step, std::uint32_t& random) {
    constexpr std::int32_t TRAIL_DIVISOR = 20;
    constexpr renderer::SortKey TRAIL_KEY{0x80065};
    constexpr std::uint32_t LAST_TRAIL_SPRITE = std::to_underlying(ids::Sprite::SMKDRK40);
    constexpr std::int32_t TRAIL_SPRITES = 3;
    constexpr std::uint32_t TRAIL_AGE_DIVISOR = 100;
    constexpr std::int32_t LEAST_TRAIL_AGE_STEP = 0x666;
    constexpr SoundRequest SPLASH{.sound = 0x37, .priority = 1, .pitch = 0x20000, .volume = 0x10000, .x = {}, .y = {}};
    const Fixed speed_y = ember.speed_y;
    ember.y += speed_y;
    ember.x += ember.speed_x;
    ember.speed_y = step.gravity + speed_y;
    ember.age = wrapping_add(ember.age, ember.age_step);

    if (spent(ember.age)) {
        return {.gone = true, .splash = std::nullopt, .trail = {}};
    }

    if (ember.y.whole() >= step.water_line) {
        SoundRequest sound = SPLASH;
        sound.x = ember.x;
        sound.y = ember.y;
        return {.gone = true, .splash = sound, .trail = {}};
    }

    const std::int32_t trail_step =
        wrapping_add(wrapping_abs(ember.speed_y.raw()), wrapping_abs(ember.speed_x.raw())) / TRAIL_DIVISOR;
    ember.trail = wrapping_add(ember.trail, trail_step);
    ember.trail_step = trail_step;
    EmberStepped stepped;

    while (ember.trail >= Fixed::ONE_RAW) {
        const auto sprite = LAST_TRAIL_SPRITE -
                            static_cast<std::uint32_t>(wrapping_mul(ember.age, TRAIL_SPRITES) >> Fixed::WHOLE_SHIFT);
        const std::uint32_t drawn = next_random(random);
        stepped.trail.push_back(
            {.key = TRAIL_KEY,
             .x = ember.x,
             .y = ember.y,
             .speed_x = {},
             .speed_y = {},
             .sprite = sprite,
             .age_step = static_cast<std::int32_t>((drawn & LOW_WORD) / TRAIL_AGE_DIVISOR) + LEAST_TRAIL_AGE_STEP});
        ember.trail = wrapping_sub(ember.trail, Fixed::ONE_RAW);
    }

    return stepped;
}

bool step_puff(Puff& puff, std::uint32_t& random) {
    puff.x += puff.speed_x;
    puff.y += puff.speed_y;
    const Fixed speed_y = puff.lift + puff.speed_y;
    const std::uint32_t drawn = next_random(random);
    puff.speed_x = jittered(puff.speed_x, high_word(drawn), puff.damping.raw());
    puff.speed_y = jittered(speed_y, low_half(drawn), puff.damping.raw());
    puff.age = wrapping_add(puff.age, puff.age_step);
    return !spent(puff.age);
}

// A bubble's message RENDER: drawn while under the water.
void draw_bubble(const Bubble& bubble, std::int32_t between_steps, std::int32_t water_line, renderer::DrawList& list) {
    constexpr renderer::SortKey BUBBLE_KEY{0x150000};
    const Fixed y = ahead(bubble.y, bubble.speed_y, between_steps);
    if (y.whole() > water_line) {
        static_cast<void>(
            list.push(renderer::WorldSprite{.key = BUBBLE_KEY,
                                            .x = ahead(bubble.x, bubble.speed_x, between_steps),
                                            .y = y,
                                            .sprite = bubble.sprite,
                                            .phase = ahead(bubble.phase, BUBBLE_PHASE_STEP, between_steps)}));
    }
}

// An ember's message RENDER: drawn while young and above the water.
void draw_ember(const Ember& ember, std::int32_t between_steps, std::int32_t water_line, renderer::DrawList& list) {
    constexpr renderer::SortKey EMBER_KEY{0x90000};
    const Fixed y = ahead(ember.y, ember.speed_y, between_steps);
    const std::int32_t age = ahead(ember.age, ember.age_step, between_steps);
    if (!spent(age) && y.whole() < water_line) {
        static_cast<void>(list.push(renderer::WorldSprite{.key = EMBER_KEY,
                                                          .x = ahead(ember.x, ember.speed_x, between_steps),
                                                          .y = y,
                                                          .sprite = ember.sprite,
                                                          .phase = age}));
    }
}

// A puff's message RENDER: drawn while young.
void draw_puff(const Puff& puff, std::int32_t between_steps, renderer::DrawList& list) {
    const std::int32_t age = ahead(puff.age, puff.age_step, between_steps);
    if (!spent(age)) {
        static_cast<void>(list.push(renderer::WorldSprite{.key = puff.key,
                                                          .x = ahead(puff.x, puff.speed_x, between_steps),
                                                          .y = ahead(puff.y, puff.speed_y, between_steps),
                                                          .sprite = puff.sprite,
                                                          .phase = age}));
    }
}

void Effects::add(const Effect& effect) {
    gone_.push_back(false);
    effects_.push_back(effect);
}

// A bubble asked for.
bool Effects::add_bubble(const BubbleStart& start, std::int32_t water_line) {
    if (bubbles_ >= MOST_BUBBLES || static_cast<std::int16_t>(start.y.whole()) < water_line) {
        return false;
    }

    ++bubbles_;
    add(make_bubble(start));
    return true;
}

// An explosion's embers.
bool Effects::add_ember(const EmberStart& start) {
    if (embers_ >= MOST_EMBERS) {
        return false;
    }

    ++embers_;
    add(make_ember(start));
    return true;
}

// A puff asked for.
bool Effects::add_puff(const PuffStart& start) {
    if (puffs_ >= MOST_PUFFS) {
        return false;
    }

    add_ring_puff(start);
    return true;
}

void Effects::add_ring_puff(const PuffStart& start) {
    ++puffs_;
    add(make_puff(start));
}

void Effects::add_popup(const ScorePopup& popup) { add(popup); }

// Each effect takes itself off its count as it goes.
void Effects::clear() {
    effects_.clear();
    gone_.clear();
    bubbles_ = 0;
    embers_ = 0;
    puffs_ = 0;
}

void Effects::remove(std::size_t index) {
    std::visit(
        [&](const auto& effect) {
            using Kind = std::decay_t<decltype(effect)>;

            if constexpr (std::is_same_v<Kind, Bubble>) {
                --bubbles_;
            } else if constexpr (std::is_same_v<Kind, Ember>) {
                --embers_;
            } else if constexpr (std::is_same_v<Kind, Puff>) {
                --puffs_;
            }
        },
        effects_[index]);
    gone_[index] = true;
}

std::vector<SoundRequest> Effects::tick(const EffectsStep& step) {
    std::vector<SoundRequest> sounds;

    // Only the effect a step is on can go during it.
    for (std::size_t index = 0; index < effects_.size(); ++index) {
        if (auto* bubble = std::get_if<Bubble>(&effects_[index])) {
            if (!step_bubble(*bubble, step.water_line, random_)) {
                remove(index);
            }
        } else if (auto* ember = std::get_if<Ember>(&effects_[index])) {
            const EmberStepped stepped = step_ember(*ember, step, random_);
            if (stepped.splash) {
                sounds.push_back(*stepped.splash);
            }

            if (stepped.gone) {
                remove(index);
            }

            for (const PuffStart& puff : stepped.trail) {
                static_cast<void>(add_puff(puff));  // appending may move the vector
            }
        } else if (auto* puff = std::get_if<Puff>(&effects_[index])) {
            if (!step_puff(*puff, random_)) {
                remove(index);
            }
        } else if (!step_score_popup(std::get<ScorePopup>(effects_[index]), step.water_line, random_)) {
            remove(index);
        }
    }

    std::vector<Effect> kept;
    kept.reserve(effects_.size());

    for (std::size_t index = 0; index < effects_.size(); ++index) {
        if (!gone_[index]) {
            kept.push_back(effects_[index]);
        }
    }

    effects_ = std::move(kept);
    gone_.assign(effects_.size(), false);
    return sounds;
}

namespace {

// Message RENDER of a bubble, an ember or a puff; false for a popup.
bool draw_sprite_effect(const Effect& effect, std::int32_t between_steps, std::int32_t water_line,
                        renderer::DrawList& list) {
    if (const auto* bubble = std::get_if<Bubble>(&effect)) {
        draw_bubble(*bubble, between_steps, water_line, list);
    } else if (const auto* ember = std::get_if<Ember>(&effect)) {
        draw_ember(*ember, between_steps, water_line, list);
    } else if (const auto* puff = std::get_if<Puff>(&effect)) {
        draw_puff(*puff, between_steps, list);
    } else {
        return false;
    }

    return true;
}

}  // namespace

void Effects::draw(std::int32_t between_steps, std::int32_t water_line, renderer::DrawList& list) const {
    for (const Effect& effect : effects_) {
        static_cast<void>(draw_sprite_effect(effect, between_steps, water_line, list));
    }
}

std::optional<TextImageError> Effects::draw(std::int32_t between_steps, std::int32_t water_line,
                                            const PopupColours& colours, PopupPictureStore& pictures,
                                            renderer::DrawList& list) const {
    std::optional<TextImageError> refused;

    for (const Effect& effect : effects_) {
        if (draw_sprite_effect(effect, between_steps, water_line, list)) {
            continue;
        }

        const auto& popup = std::get<ScorePopup>(effect);
        const auto drawn = draw_score_popup(popup, between_steps, water_line, colours.background, colours.border,
                                            pictures.popup(popup.picture, popup.face), list);
        if (!drawn && !refused) {
            refused = drawn.error();
        }
    }

    return refused;
}

}  // namespace wh::renderer::match_view

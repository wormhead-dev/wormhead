// SPDX-License-Identifier: GPL-3.0-or-later
// wh::renderer::match_view::Effects -- the short-lived effects WA.exe parents
// under its event listener at registry key (0, 24): rising bubbles (kind 27),
// the embers an explosion throws (kind 16), the puffs of smoke that trail them
// and ring explosions (kind 22) and drowned worms' damage figures (kind 29).
// The listener passes its messages to them in the order they were made, so each
// step's message PRESENTATION moves them on (a new effect made during it moves on too) and
// each frame's message RENDER draws them.
//
// They draw from the effects' generator (seeded with the match seed), and an
// ember that reaches the water asks for a splash sound. None of it is in the
// match's stream.
#pragma once

#include <wh/math/fixed.hh>
#include <wh/renderer/list/draw_list.hh>
#include <wh/renderer/match_view/effects/score_popup.hh>

#include <cstddef>
#include <cstdint>
#include <optional>
#include <variant>
#include <vector>

namespace wh::renderer::match_view {

// A rising bubble (kind 27).
struct Bubble {
    math::Fixed x{};
    math::Fixed y{};
    math::Fixed speed_x{};
    math::Fixed speed_y{};
    math::Fixed rise{};          // 0.4 + 0.6 * size; 0.3 of it lifts the bubble each step
    std::int32_t phase = 0;      // the animation, 0x189 a step
    std::uint32_t sprite = 0;    // bubble1.spr to bubble4.spr by size (623 + size - 1)

    friend constexpr bool operator==(const Bubble&, const Bubble&) = default;
};

// An ember (kind 16): it falls, leaves a puff every pixel and a twentieth of
// its speed, and goes at age 1.0 or at the water.
struct Ember {
    std::int32_t trail = 0;       // a puff each whole 1.0
    std::int32_t trail_step = 0;  // (|speed_x| + |speed_y|) / 20 of the last step
    std::int32_t age = 0;
    std::int32_t age_step = 0;
    std::uint32_t sprite = 0;
    math::Fixed x{};
    math::Fixed y{};
    math::Fixed speed_x{};
    math::Fixed speed_y{};

    friend constexpr bool operator==(const Ember&, const Ember&) = default;
};

// A puff of smoke (kind 22): it drifts, rises and goes at age 1.0.
struct Puff {
    renderer::SortKey key{};
    math::Fixed x{};
    math::Fixed y{};
    math::Fixed speed_x{};
    math::Fixed speed_y{};
    std::int32_t age = 0;
    std::int32_t age_step = 0;
    std::uint32_t sprite = 0;
    math::Fixed damping{};        // 0.95
    math::Fixed lift{};           // -0.15 a step

    friend constexpr bool operator==(const Puff&, const Puff&) = default;
};

using Effect = std::variant<Bubble, Ember, Puff, ScorePopup>;

// The colours a popup's text is drawn in.
struct PopupColours {
    std::int32_t background = 0;
    std::int32_t border = 0;
};

// What a bubble, an ember or a puff starts from (the spawners' payloads).
struct BubbleStart {
    math::Fixed x{};
    math::Fixed y{};
    math::Fixed speed_x{};
    math::Fixed speed_y{};
    std::int32_t size = 0;  // 1..4
};

struct EmberStart {
    math::Fixed x{};
    math::Fixed y{};
    math::Fixed speed_x{};
    math::Fixed speed_y{};
    std::uint32_t sprite = 0;
    std::int32_t age_step = 0;
};

struct PuffStart {
    renderer::SortKey key{};
    math::Fixed x{};
    math::Fixed y{};
    math::Fixed speed_x{};
    math::Fixed speed_y{};
    std::uint32_t sprite = 0;
    std::int32_t age_step = 0;
};

// A positional sound an effect asks for (queued, then given its position), its
// words in the sound queue's order as wh-sim's SoundQueued names them.
struct SoundRequest {
    std::int32_t sound = 0;
    std::int32_t priority = 0;
    std::int32_t pitch = 0;   // 16.16
    std::int32_t volume = 0;  // 16.16
    math::Fixed x{};
    math::Fixed y{};

    friend constexpr bool operator==(const SoundRequest&, const SoundRequest&) = default;
};

// The ember's splash (queued with its position) goes to the sound queue only
// while it has room and the match has a sound engine; the caller decides that.
//
// What a step's movement reads from the match: the water line (whole pixels)
// and gravity.
struct EffectsStep {
    std::int32_t water_line = 0;
    math::Fixed gravity{};
};

// Each kind on its own, for a caller that keeps the effects itself (the
// game's own objects): what its initializer makes from a start, its
// message PRESENTATION with the effects' generator, and its message RENDER.

// A bubble's start.
[[nodiscard]] Bubble make_bubble(const BubbleStart& start);
// An ember's start.
[[nodiscard]] Ember make_ember(const EmberStart& start);
// A puff's start.
[[nodiscard]] Puff make_puff(const PuffStart& start);

// A bubble's message PRESENTATION: false once the bubble has reached the water line and
// goes.
[[nodiscard]] bool step_bubble(Bubble& bubble, std::int32_t water_line, std::uint32_t& random);

// What an ember's step asks for: whether it goes, the splash it makes going
// into the water, and the puffs its trail leaves (each spawned through a puff's
// own start, in order).
struct EmberStepped {
    bool gone = false;
    std::optional<SoundRequest> splash;
    std::vector<PuffStart> trail;
};

// An ember's message PRESENTATION.
[[nodiscard]] EmberStepped step_ember(Ember& ember, const EffectsStep& step, std::uint32_t& random);

// A puff's message PRESENTATION: false once the puff is spent and goes.
[[nodiscard]] bool step_puff(Puff& puff, std::uint32_t& random);

// Message RENDER of each: drawn ahead by the place between steps.
void draw_bubble(const Bubble& bubble, std::int32_t between_steps, std::int32_t water_line, renderer::DrawList& list);
void draw_ember(const Ember& ember, std::int32_t between_steps, std::int32_t water_line, renderer::DrawList& list);
void draw_puff(const Puff& puff, std::int32_t between_steps, renderer::DrawList& list);

class Effects {
public:
    // The effects' generator starts from the match seed, as the match is reset.
    explicit Effects(std::uint32_t seed) : random_(seed) {}

    // A bubble, while fewer than 96 bubbles rise and the bubble starts at or
    // below the water line; false otherwise.
    bool add_bubble(const BubbleStart& start, std::int32_t water_line);
    // The explosion's ember spawner: while fewer than 24 embers fly.
    bool add_ember(const EmberStart& start);
    // While fewer than 48 puffs drift.
    bool add_puff(const PuffStart& start);
    // A puff alone, as the ring spawner makes it: no limit.
    void add_ring_puff(const PuffStart& start);
    // No limit.
    void add_popup(const ScorePopup& popup);

    // Message PRESENTATION to each effect in turn, the ones made during it included. The
    // sounds the embers asked for, in order.
    std::vector<SoundRequest> tick(const EffectsStep& step);
    // Message RENDER to each effect in turn but the popups.
    void draw(std::int32_t between_steps, std::int32_t water_line, renderer::DrawList& list) const;
    // Message RENDER to each effect in turn, the popups through their own
    // pictures: the first popup's refusal, the rest drawn.
    [[nodiscard]] std::optional<TextImageError> draw(std::int32_t between_steps, std::int32_t water_line,
                                                     const PopupColours& colours, PopupPictureStore& pictures,
                                                     renderer::DrawList& list) const;

    // Every effect gone with the listener, as a reload drops it; the
    // generator stays.
    void clear();

    // The effects in the listener's order.
    [[nodiscard]] const std::vector<Effect>& effects() const { return effects_; }

    [[nodiscard]] std::uint32_t random() const { return random_; }

    [[nodiscard]] std::int32_t bubbles() const { return bubbles_; }

    [[nodiscard]] std::int32_t embers() const { return embers_; }

    [[nodiscard]] std::int32_t puffs() const { return puffs_; }

private:
    void add(const Effect& effect);
    void remove(std::size_t index);

    std::vector<Effect> effects_;
    // The effects gone during a step: the game empties their places and
    // closes them up later, keeping the order.
    std::vector<bool> gone_;
    std::uint32_t random_;
    std::int32_t bubbles_ = 0;
    std::int32_t embers_ = 0;
    std::int32_t puffs_ = 0;
};

}  // namespace wh::renderer::match_view

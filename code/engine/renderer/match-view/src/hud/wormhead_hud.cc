// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/renderer/match_view/hud/wormhead_hud.hh>

#include <wh/ids/sprite_ids.hh>
#include <wh/math/fixed.hh>
#include <wh/math/wrapping.hh>
#include <wh/renderer/list/record.hh>
#include <wh/sim/state/rules.hh>

#include <algorithm>
#include <cstdlib>
#include <optional>
#include <utility>
#include <variant>

namespace wh::renderer::match_view {

namespace {

using math::Fixed;
using math::wrapping_add;
using math::wrapping_sub;

constexpr std::int32_t OPAQUE = 0x10000;
// The team colours' slots come first; 6 is the plain one, which the replay
// clock and a calm ready prompt take.
constexpr std::int32_t PLAIN_SLOT = 6;
// The key of the game's own text on the screen (the board's line, the ready
// prompt, the clocks), in front of its pictures: the weapon panel's is 2.
constexpr renderer::SortKey TEXT_KEY{0};
// Pixels from the view's top. The board's line starts 3.5 down in a box 25
// high, and the instant replay pushes it 10 further, to 38.5.
constexpr std::int32_t TOP_MARGIN = 41;
// The gap left under what the line makes way for.
constexpr std::int32_t LINE_GAP = 2;
// The side of the instant replay's "R" (replay.spr).
constexpr std::int32_t REPLAY_SIDE = 60;

std::int32_t half_of(std::int32_t pixels) { return Fixed::from_int(pixels).raw() / 2; }

// A picture's place on the screen: its middle, 16.16 from the view's, and its
// size in pixels.
struct Placed {
    std::int32_t x = 0;
    std::int32_t y = 0;
    std::int32_t width = 0;
    std::int32_t height = 0;
};

// Where `record` is on the screen, if the line makes way for it: the game's
// text, or the instant replay's "R". Not a picture such as the weapon panel,
// which can be as tall as the view and would push the line off it.
std::optional<Placed> placed(const renderer::Record& record) {
    if (const auto* image = std::get_if<renderer::ScreenImage>(&record); image != nullptr && image->key == TEXT_KEY) {
        return Placed{.x = image->x.raw(),
                      .y = image->y.raw(),
                      .width = image->source_right,
                      .height = image->source_bottom - image->source_top};
    }

    const auto* sprite = std::get_if<renderer::ScreenSprite>(&record);
    if (sprite != nullptr && sprite->sprite == std::to_underlying(ids::Sprite::REPLAY)) {
        return Placed{.x = sprite->x.raw(), .y = sprite->y.raw(), .width = REPLAY_SIDE, .height = REPLAY_SIDE};
    }

    return std::nullopt;
}

bool overlap(const Placed& one, const Placed& other) {
    return std::abs(wrapping_sub(one.x, other.x)) < half_of(one.width) + half_of(other.width) &&
           std::abs(wrapping_sub(one.y, other.y)) < half_of(one.height) + half_of(other.height);
}

// `line` where it is, or the nearest place below that covers none of the text
// in `list`.
Placed clear_of(const renderer::DrawList& list, Placed line) {
    const auto covered = [&line](const renderer::Record& record) {
        const std::optional<Placed> other = placed(record);
        return other && overlap(line, *other);
    };
    const auto records = list.records();
    for (auto found = std::ranges::find_if(records, covered); found != records.end();
         found = std::ranges::find_if(records, covered)) {
        const Placed other = placed(*found).value();
        line.y = wrapping_add(other.y, half_of(other.height + line.height + (2 * LINE_GAP)));
    }

    return line;
}

}  // namespace

WormheadHudScene wormhead_hud_scene(const sim::MatchState& match, const HudLook& look, std::string_view phase) {
    return {.phase = match.settings.rules().wormhead() ? std::string(phase) : std::string(),
            .screen_height = look.view_height,
            .background = hud_colour(look, HudColour::BACKGROUND),
            .border = hud_colour(look, HudColour::TEXT_BORDER)};
}

std::expected<void, TextImageError> draw_wormhead_hud(const WormheadHudScene& scene, BoardPictures& pictures,
                                                      renderer::DrawList& list) {
    if (scene.phase.empty()) {
        return {};
    }

    const auto drawn = pictures.render(LineText::WORMHEAD_PHASE, {.text = scene.phase,
                                                                  .slot = PLAIN_SLOT,
                                                                  .background = scene.background,
                                                                  .border = scene.border,
                                                                  .alpha = OPAQUE});
    if (!drawn) {
        return std::unexpected(drawn.error());
    }

    const Placed line =
        clear_of(list, {.x = 0,
                        .y = wrapping_sub(half_of((2 * TOP_MARGIN) + drawn->height), half_of(scene.screen_height)),
                        .width = drawn->width,
                        .height = drawn->height});
    static_cast<void>(list.push(renderer::ScreenImage{.key = TEXT_KEY,
                                                      .x = Fixed::from_raw(line.x),
                                                      .y = Fixed::from_raw(line.y),
                                                      .image = drawn->image,
                                                      .source_top = 0,
                                                      .source_right = drawn->width,
                                                      .source_bottom = drawn->height,
                                                      .blit_flags = 0}));
    return {};
}

}  // namespace wh::renderer::match_view

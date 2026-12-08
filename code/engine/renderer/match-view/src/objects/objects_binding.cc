// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/renderer/match_view/objects/objects_binding.hh>

#include <wh/renderer/match_view/worms/worm_draw.hh>

#include <algorithm>
#include <cstddef>

namespace wh::renderer::match_view {

namespace {

// The sway's steps a display tick.
constexpr std::int32_t SWAY_FLOATING = 0x51E;
constexpr std::int32_t SWAY_FALLING = 0xA3D;
constexpr std::int32_t SWAY_FALLING_CARD = 0x28F;

}  // namespace

std::int32_t object_handle(const sim::MatchState& match, std::int32_t handle_slot) {
    const sim::HandleRegistry& handles = match.data.handles;
    return draw_handle(handle_slot, handles.handle_to_slot, handles.capacity, handles.next_handle);
}

ObjectLabels object_labels(const sim::MatchState& match, const sim::SettingsBlock& settings, const HudLook& look,
                           const LabelSwitches& switches) {
    return {.tags_left_off = switches.tags_left_off,
            .compact_tags = match.data.random.score_spending_blocked != 0,
            .tags_see_through = switches.tags_see_through,
            .precise = look.precise && settings.plays_recording != 0,
            .contents_shown = switches.contents_shown,
            .frame_count = look.frames_shown,
            .background = hud_colour(look, HudColour::BACKGROUND),
            .border = hud_colour(look, HudColour::TEXT_BORDER),
            .highlight = hud_colour(look, HudColour::HIGHLIGHT)};
}

std::int32_t crate_sway_step(const sim::Crate& crate) {
    switch (static_cast<sim::CrateState>(crate.entity.block.state)) {
    case sim::CrateState::PARACHUTE:
    case sim::CrateState::SINKING:
        return SWAY_FLOATING;
    case sim::CrateState::FALLING:
        return crate.block.contents.kind == sim::CrateKind::WEAPONS ? SWAY_FALLING_CARD : SWAY_FALLING;
    default:
        return 0;
    }
}

bool crate_sway_restarts(sim::CrateState state) {
    return state >= sim::CrateState::PARACHUTE && state <= sim::CrateState::FALLING;
}

CrateScene crate_scene(const sim::MatchState& match, const sim::Crate& crate, const sim::EntityBlock& drawn,
                       const ObjectLabels& labels, std::span<const std::string_view> weapon_names, std::int32_t sway) {
    const sim::CrateContents& contents = crate.block.contents;
    const ids::Weapon weapon = contents.hidden == sim::CrateReveal::KNOWN ? contents.weapon : ids::Weapon::NONE;
    const auto number = std::to_underlying(weapon);
    std::string_view name{};
    if (number > 0 && static_cast<std::size_t>(number) < weapon_names.size()) {
        name = weapon_names[static_cast<std::size_t>(number)];
    }

    return {.x = drawn.x,
            .y = drawn.y,
            .handle = object_handle(match, crate.block.handle_slot),
            .look = contents.kind,
            .state = static_cast<sim::CrateState>(drawn.state),
            .target = static_cast<CrateTarget>(contents.target),
            .ends_match = contents.ends_match != 0,
            .weapon = weapon,
            .weapon_name = name,
            .select_worm_flashes = match.setup.select_worm_super != 0,
            .sway = sway,
            .parachute_wait = crate.block.parachute_wait,
            .fuse_ms = crate.block.fuse_ms,
            .drowned = drawn.drowned != 0,
            .labels = labels};
}

CratePointerScene crate_pointer_scene(const sim::MatchState& match, const sim::Crate& crate,
                                      const sim::EntityBlock& drawn, const HudLook& look,
                                      const renderer::Camera& camera) {
    return {.x = drawn.x,
            .y = drawn.y,
            .handle = object_handle(match, crate.block.handle_slot),
            .counted = crate.block.contents.counted != 0,
            .every_crate = false,
            .view_x = camera.x,
            .view_y = camera.y,
            .view_width = look.screen_width,
            .view_height = look.screen_height,
            .logic_version = match.settings.logic_version,
            .background = hud_colour(look, HudColour::BACKGROUND),
            .border = hud_colour(look, HudColour::TEXT_BORDER)};
}

FireScene fire_scene(const sim::MatchState& match, const sim::Fire& fire, const HudLook& look) {
    const sim::FireBlock& block = fire.block;
    return {.x = block.x,
            .y = block.y,
            .speed_x = block.speed_x,
            .speed_y = block.speed_y,
            .heat = block.heat,
            .flicker = block.flicker,
            .jitter_x = math::Fixed::from_raw(block.jitter_x),
            .jitter_y = math::Fixed::from_raw(block.jitter_y),
            .blown = block.blown != 0,
            .key = static_cast<std::int32_t>(fire.sprite_key),
            .wind = math::Fixed::from_raw(match.world.water.wind),
            .gravity = math::Fixed::from_raw(match.world.water.gravity),
            .between_frames = look.between_steps};
}

// What an oil drum's drawing reads.
OilDrumScene oil_drum_scene(const sim::MatchState& match, const sim::OilDrum& drum, const sim::EntityBlock& drawn,
                            const HudLook& look) {
    return {.x = drawn.x,
            .y = drawn.y,
            .handle = object_handle(match, drum.block.handle_slot),
            .push_damage = drum.block.push_damage,
            .push_damage_limit = drum.block.push_damage_limit,
            .drowned = drawn.drowned != 0,
            .frame_count = look.frames_shown};
}

std::int32_t team_grave_sprite(const sim::SettingsBlock& settings, std::int32_t team) {
    // A gravestone always belongs to one of the six teams.
    return settings.roster.at(static_cast<std::size_t>(team - 1)).grave;
}

// What a gravestone's drawing reads.
GravestoneScene gravestone_scene(const sim::MatchState& match, const sim::Gravestone& grave,
                                 const sim::EntityBlock& drawn, const sim::SettingsBlock& settings,
                                 const std::array<GravePicture, 2>& pictures) {
    return {.x = drawn.x,
            .y = drawn.y,
            .handle = object_handle(match, grave.block.handle_slot),
            .team_sprite = team_grave_sprite(settings, grave.block.team),
            .spin = grave.block.spin,
            .has_drowned = grave.block.has_drowned != 0,
            .sprite_spin = static_cast<std::int32_t>(grave.block.sprite_spin),
            .pictures = pictures};
}

// What a mine's drawing (with its label) reads.
MineScene mine_scene(const sim::MatchState& match, const sim::Mine& mine, const sim::EntityBlock& drawn,
                     const sim::SettingsBlock& settings, const HudLook& look, const ObjectLabels& labels,
                     std::optional<std::int32_t> registry_fuse) {
    const sim::MineBlock& block = mine.block;
    return {.x = drawn.x,
            .y = drawn.y,
            .angle = static_cast<std::int32_t>(drawn.angle),
            .spin = drawn.spin,
            .handle = object_handle(match, block.handle_slot),
            .drowned = drawn.drowned != 0,
            .halve_impulse = drawn.halve_impulse != 0,
            .set_off = block.set_off != 0,
            .fuse_ms = block.fuse_ms,
            .dud = block.dud != 0,
            .launch_last = block.launch.shot.back(),
            .placed_mine_fuse = settings.placed_mine_fuse,
            .registry_fuse = block.fuse_ms < 0 ? registry_fuse : std::nullopt,
            .between_frames = look.between_steps,
            .labels = labels};
}

}  // namespace wh::renderer::match_view

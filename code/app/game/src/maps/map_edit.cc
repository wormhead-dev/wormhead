// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/game/maps/map_edit.hh>

#include <wh/assets/maps/map.hh>
#include <wh/assets/pictures/colour_cut.hh>
#include <wh/assets/pictures/paletted_picture.hh>
#include <wh/game/maps/match_map.hh>
#include <wh/match_setup/quick_options.hh>
#include <wh/shopper_map_generator/shopper_map.hh>

#include <algorithm>
#include <cstdint>
#include <optional>
#include <span>
#include <utility>
#include <variant>
#include <vector>

namespace wh::game {

namespace {

constexpr std::int32_t FULL_PERCENT = 100;
constexpr std::int32_t LAST_FRAME = PERCENT_FRAMES - 1;
// Reseed's step: x' = 1664525 x + 1013904223.
constexpr std::uint32_t RESEED_MULTIPLIER = 1'664'525U;
constexpr std::uint32_t RESEED_INCREMENT = 1'013'904'223U;
// A map without the indestructible border.
constexpr std::int32_t NO_BORDER = 1;
constexpr std::int32_t MOST_WATER_PERCENT = 100;
// The outline of a map that isn't one of the generator's four.
constexpr std::int32_t OWN_OUTLINE = -1;

// The frame a percent loads as in the editor: (percent * 9 + 50) / 100.
std::int32_t frame_of(std::int32_t percent) {
    return std::clamp((percent * LAST_FRAME + FULL_PERCENT / 2) / FULL_PERCENT, 0, LAST_FRAME);
}

std::int32_t stepped(std::int32_t at, std::int32_t count, match_setup::StepWay way) {
    return way == match_setup::StepWay::UP ? (at + 1) % count : (at + count - 1) % count;
}

std::uint32_t reseeded(std::uint32_t seed) { return (seed * RESEED_MULTIPLIER) + RESEED_INCREMENT; }

void step_percent(std::int32_t& percent, match_setup::StepWay way) {
    percent = FULL_PERCENT * stepped(frame_of(percent), PERCENT_FRAMES, way) / LAST_FRAME;
}

// The header the editor's generator makes `source` from: none for a map file
// of a picture, whose header holds its theme but not its land.
std::optional<assets::MapHeader> generated_header(const MatchMapSource& source) {
    if (const auto* file = std::get_if<MapFile>(&source)) {
        const auto thm = assets::read_thm(file->thm);
        return thm && thm->type == assets::ThmType::GENERATED ? std::optional(thm->header) : std::nullopt;
    }

    return map_header(source);
}

// A drawn map's file, read.
std::optional<assets::ThmFile> drawn_file(const MatchMapSource& source) {
    const auto* file = std::get_if<MapFile>(&source);
    if (file == nullptr) {
        return std::nullopt;
    }

    auto thm = assets::read_thm(file->thm);
    return thm && thm->type == assets::ThmType::DRAWN ? std::optional(*std::move(thm)) : std::nullopt;
}

// A map file of a picture as the editor reads it, its PNG after the type.
std::optional<assets::MapPicture> file_picture(const MatchMapSource& source) {
    const auto* file = std::get_if<MapFile>(&source);
    const auto png = file != nullptr ? assets::thm_png(file->thm) : std::nullopt;
    if (!png) {
        return std::nullopt;
    }
    auto picture = assets::read_map_png(*png, assets::MapPngOptions{.mode = assets::MapReadMode::EDITOR});
    return picture ? std::optional(std::move(*picture)) : std::nullopt;
}

}  // namespace

MapEdit::MapEdit(const MatchMapSource& source)
    : map_(generated_header(source).or_else([] { return map_header(seeded_map(0)); }).value())
    , source_(map_) {
    if (auto picture = file_picture(source)) {
        load_png(std::move(*picture));
    } else if (auto drawn = drawn_file(source)) {
        load_drawn(drawn->header, std::move(drawn->ltri_picture));
        shopper_ = std::get<MapFile>(source).shopper;
        changed();
    }
}

// A loaded colour map's header: the bridges' and the objects' sliders aren't
// loaded, and water outside 0 to 100 is 0.
void MapEdit::take_header(const assets::MapHeader& header) {
    const assets::MapHeader kept = map_;
    map_ = header;
    map_.objects_percent = kept.objects_percent;
    map_.bridges_percent = kept.bridges_percent;
    if (map_.water_percent < 0 || map_.water_percent > MOST_WATER_PERCENT) {
        map_.water_percent = 0;
    }
}

void MapEdit::load_drawn(const assets::MapHeader& header, std::vector<std::uint8_t> land) {
    leave_land();
    picture_.reset();
    image_.reset();
    keep_generated();
    map_ = header;
    land_ = std::move(land);
    changed();
}

void MapEdit::load_png(assets::MapPicture picture) {
    drop_land();
    take_header(picture.header);
    picture_ = std::move(picture);
    image_ = assets::write_map_png_image(*picture_).value();
    changed();
}

void MapEdit::load_cus(assets::CusMap map) {
    drop_land();
    take_header_theme_zero(map.header);
    take_picture(std::move(map.picture));
}

// WA's map editor loads an .img or a land.dat with the header zero but for the
// border box, which it checks.
void MapEdit::load_picture(assets::PalettedPicture picture) {
    drop_land();
    assets::MapHeader header;
    header.no_indestructible_border = 1;
    take_header_theme_zero(header);
    take_picture(std::move(picture));
}

void MapEdit::import_picture(assets::PalettedPicture picture) {
    drop_land();
    take_picture(std::move(picture));
}

void MapEdit::drop_land() {
    making_.reset();
    shopper_.reset();
    land_.clear();
    generated_.reset();
}

void MapEdit::leave_land() {
    if (generated_) {
        map_.objects_percent = generated_->sliders.objects_percent;
        map_.bridges_percent = generated_->sliders.bridges_percent;
        map_.water_percent = generated_->water_percent;
    }

    drop_land();
}

void MapEdit::keep_generated() {
    generated_ =
        Generated{.sliders = {.objects_percent = map_.objects_percent, .bridges_percent = map_.bridges_percent},
                  .water_percent = map_.water_percent};
}

void MapEdit::take_header_theme_zero(const assets::MapHeader& header) {
    const std::int32_t version = map_.terrain().version;
    take_header(header);
    map_.terrain_word = assets::pack_terrain({.index = 0, .version = version});
    map_.reserved = 0;
    map_.spawn_quota = 0;
}

void MapEdit::take_picture(assets::PalettedPicture&& loaded) {
    assets::PalettedPicture taken = std::move(loaded);
    assets::MapPicture picture;
    picture.width = taken.width;
    picture.height = taken.height;
    picture.palette = taken.palette;
    picture.palette_count = taken.palette_count;
    picture.pixels = std::move(taken.pixels);
    picture_ = std::move(picture);
    image_ = assets::write_map_png_image(*picture_).value();
    changed();
}

// The map the match plays: the header, or the land or the picture with the
// header as the editor writes it, its last word 0. A colour map's rows stay
// deflated, so only its header chunk is written again.
void MapEdit::changed() {
    assets::MapHeader written = map_;
    written.reserved = 0;
    if (image_) {
        source_ = MapFile{.thm = assets::write_png_thm(written, *image_)};
    } else if (drawn()) {
        source_ = MapFile{.thm = assets::write_drawn_thm(written, land_), .shopper = shopper_};
    } else {
        source_ = map_;
    }
}

MapFile MapEdit::map_file() const {
    if (const auto* file = std::get_if<MapFile>(&source_)) {
        return *file;
    }
    return MapFile{.thm = assets::write_generated_thm(map_)};
}

std::optional<std::vector<std::uint8_t>> MapEdit::saved_png() const {
    const auto* file = std::get_if<MapFile>(&source_);
    const auto png = file != nullptr ? assets::thm_png(file->thm) : std::nullopt;
    if (!png) {
        return std::nullopt;
    }
    return std::vector<std::uint8_t>(png->begin(), png->end());
}

std::optional<std::vector<std::uint8_t>> MapEdit::saved_bit() const {
    const auto* file = std::get_if<MapFile>(&source_);
    if (!drawn() || file == nullptr) {
        return std::nullopt;
    }

    const auto level = std::span(file->thm).subspan(assets::THM_TYPE_BYTES);
    return std::vector<std::uint8_t>(level.begin(), level.end());
}

bool MapEdit::too_many_colours() const { return picture_ && picture_->palette_count > assets::MOST_MAP_COLOURS; }

void MapEdit::cut_colours() {
    if (!picture_ || !too_many_colours()) {
        return;
    }
    assets::MapPicture& colour_map = *picture_;
    assets::PalettedPicture picture;
    picture.width = colour_map.width;
    picture.height = colour_map.height;
    picture.palette = colour_map.palette;
    picture.palette_count = colour_map.palette_count;
    picture.pixels = std::move(colour_map.pixels);
    take_picture(assets::cut_map_colours(picture));
}

bool MapEdit::unplayable_size() const {
    return picture_ && assets::map_size_error(picture_->width, picture_->height, map_.cavern != 0).has_value();
}

std::int32_t MapEdit::shape() const {
    if (shapeless()) {
        return 0;
    }

    if (const auto style = making_ ? std::optional(making_->style) : shopper_) {
        return FIRST_SHOPPER_SHAPE + std::to_underlying(*style);
    }

    return (map_.cavern != 0 ? MAP_OUTLINES : 0) + std::clamp(map_.variant, 0, MAP_OUTLINES - 1);
}

void MapEdit::roll(std::int32_t shape, std::uint32_t seed, std::uint32_t object_seed) {
    if (colour()) {
        return;
    }
    const std::int32_t held = std::clamp(shape, 0, MAP_SHAPES - 1);
    if (held >= FIRST_SHOPPER_SHAPE) {
        const Sliders sliders =
            making_ || drawn() ? Sliders{.objects_percent = objects_percent(), .bridges_percent = bridges_percent()}
                               : Sliders{};
        making_ = Making{.style = static_cast<shopper_map_generator::ShopperStyle>(held - FIRST_SHOPPER_SHAPE),
                         .seed = seed,
                         .object_seed = object_seed,
                         .sliders = sliders};
        return;
    }

    leave_land();
    map_.seed = seed;
    map_.object_seed = object_seed;
    map_.cavern = held >= MAP_OUTLINES ? 1 : 0;
    map_.variant = held % MAP_OUTLINES;
    map_.spawn_quota = assets::DEFAULT_SPAWN_QUOTA;
    changed();
}

std::optional<shopper_map_generator::ShopperMapRequest> MapEdit::making() const {
    return making_.transform([](const Making& map) {
        return shopper_map_generator::ShopperMapRequest{.style = map.style, .seed = map.seed};
    });
}

void MapEdit::take_shopper_land(std::optional<std::vector<std::uint8_t>> land) {
    const std::optional<Making> made = std::exchange(making_, std::nullopt);
    if (!made || !land) {
        return;
    }

    if (!drawn()) {
        keep_generated();
    }

    map_.objects_percent = made->sliders.objects_percent;
    map_.bridges_percent = made->sliders.bridges_percent;
    map_.water_percent = 0;
    land_ = *std::move(land);
    shopper_ = made->style;
    map_.seed = made->seed;
    map_.object_seed = made->object_seed;
    map_.cavern = 0;
    map_.variant = OWN_OUTLINE;
    map_.spawn_quota = assets::DEFAULT_SPAWN_QUOTA;
    changed();
}

std::int32_t MapEdit::objects_percent() const {
    return making_ ? making_->sliders.objects_percent : map_.objects_percent;
}

std::int32_t MapEdit::bridges_percent() const {
    return making_ ? making_->sliders.bridges_percent : map_.bridges_percent;
}

void MapEdit::reseed() {
    if (making_) {
        making_->object_seed = reseeded(making_->object_seed);
        return;
    }

    std::uint32_t& stepped_seed = colour() ? map_.seed : map_.object_seed;
    stepped_seed = reseeded(stepped_seed);
    changed();
}

void MapEdit::step_theme(match_setup::StepWay way) {
    const auto count = static_cast<std::int32_t>(assets::TERRAIN_COUNT);
    const auto index = static_cast<std::uint32_t>(stepped(static_cast<std::int32_t>(map_.terrain().index), count, way));
    const std::int32_t version = colour() ? map_.terrain().version : 0;
    map_.terrain_word = assets::pack_terrain({.index = index, .version = version});
    changed();
}

void MapEdit::step_bridges(match_setup::StepWay way) {
    if (making_) {
        step_percent(making_->sliders.bridges_percent, way);
    } else if (!colour()) {
        step_percent(map_.bridges_percent, way);
        changed();
    }
}

void MapEdit::step_objects(match_setup::StepWay way) {
    if (making_) {
        step_percent(making_->sliders.objects_percent, way);
    } else if (!colour()) {
        step_percent(map_.objects_percent, way);
        changed();
    }
}

void MapEdit::step_border() {
    map_.no_indestructible_border = indestructible_border() ? NO_BORDER : 0;
    changed();
}

}  // namespace wh::game

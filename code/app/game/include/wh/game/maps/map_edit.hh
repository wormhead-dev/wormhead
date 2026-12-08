// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <wh/assets/maps/map.hh>
#include <wh/assets/pictures/colour_cut.hh>
#include <wh/assets/pictures/paletted_picture.hh>
#include <wh/game/maps/match_map.hh>
#include <wh/match_setup/quick_options.hh>

#include <cstddef>
#include <cstdint>
#include <optional>
#include <vector>

namespace wh::game {

// The Map editor's shapes: its four outlines as islands, then as caverns,
// as its eight pictures show them.
inline constexpr std::int32_t MAP_OUTLINES = 4;
inline constexpr std::int32_t MAP_SHAPES = 2 * MAP_OUTLINES;
// The bridges' and the objects' pictures have ten frames each: frame f is
// 100 * f / 9 percent.
inline constexpr std::int32_t PERCENT_FRAMES = 10;

// A map as the Map editor's Generate tab changes it: the header the game
// saves and builds the map from, and for a colour map (a picture the editor
// loaded) its picture as well.
class MapEdit {
public:
    // The match's map as a generated map: a seeded map's own seeds, shape,
    // objects, bridges and theme, rolled as the game rolls them; a
    // generated map file's header. A map of the map library, a map file of
    // a picture, which the generator doesn't make, and a map file that
    // doesn't read have none: the editor opens on the random map seed 0
    // rolls, as Match setup does before it has a map.
    // A map file of a picture opens as a colour map.
    explicit MapEdit(const MatchMapSource& source);

    // The header; a colour map's spawn quota is the version its waLV chunk
    // carries (0 for a picture without one).
    [[nodiscard]] const assets::MapHeader& map() const { return map_; }

    // A colour map's picture; none for a generated map. Its own header is
    // not kept: map() is the one the editor writes.
    [[nodiscard]] const std::optional<assets::MapPicture>& picture() const { return picture_; }

    [[nodiscard]] bool colour() const { return picture_.has_value(); }

    // A .PNG as WA's map editor loads it, after read_map_png's editor path: its
    // header, but the bridges' and the objects' percents stay the editor's, and
    // water outside 0 to 100 is 0.
    void load_png(assets::MapPicture picture);
    // A .CUS: its header the same way, theme 0 of the version the editor
    // had, the version 0, and 1920 x 696 pixels of its 65 colours.
    void load_cus(assets::CusMap map);
    // An .IMG or a .DAT (read_editor_img, read_editor_dat): seeds, cavern
    // and shape 0, the border off, water 0, theme 0 of the version the
    // editor had, the version 0; the bridges' and the objects' percents
    // stay the editor's.
    void load_picture(assets::PalettedPicture picture);
    // A picture Import made (assets::import_picture), as a colour map. The
    // header stays as it was, as WA.exe's Import leaves it.
    void import_picture(assets::PalettedPicture picture);

    // The map the match plays: a generated map's header, or a colour map as
    // data\current.thm of type 3.
    [[nodiscard]] const MatchMapSource& source() const { return source_; }

    // The map as data\current.thm, as the editor's OK writes it for a host to
    // send: type 2 and the header, or type 3 and the PNG.
    [[nodiscard]] MapFile map_file() const;
    // A colour map as the editor saves it (a .PNG); none for a generated map.
    [[nodiscard]] std::optional<std::vector<std::uint8_t>> saved_png() const;
    // A colour map of more than assets::MOST_MAP_COLOURS colours, which
    // cut_colours cuts before the map is used or saved.
    [[nodiscard]] bool too_many_colours() const;
    // A colour map of too many colours cut to 112 and black
    // (assets::cut_map_colours), as WA.exe cuts it on OK and Save. Any other
    // map stays as it is.
    void cut_colours();
    // A colour map of a size no match plays (assets::map_size_error). An
    // .IMG or a .DAT loads at any size; a .PNG's size is checked as it loads.
    [[nodiscard]] bool unplayable_size() const;

    // The shape's picture: the outline, past 3 building as 3, and 4 more for
    // a cavern.
    [[nodiscard]] std::int32_t shape() const;

    [[nodiscard]] bool indestructible_border() const { return map_.no_indestructible_border == 0; }

    // A new map of `shape` from `seed` and `object_seed`, as a shape's picture
    // makes one, with places for 18 worms. A colour map disables the shapes.
    void roll(std::int32_t shape, std::uint32_t seed, std::uint32_t object_seed);
    // The next object seed, as Reseed steps it: the objects and bridges move,
    // the outline stays. A colour map steps its seed instead, which only the
    // island under the picture comes from.
    void reseed();
    // The game's 29 themes, going round. A colour map keeps its theme's
    // version.
    void step_theme(match_setup::StepWay way);
    // A picture's frame, going round; the percent the map came with stays
    // until it's stepped. A colour map disables both.
    void step_bridges(match_setup::StepWay way);
    void step_objects(match_setup::StepWay way);
    void step_border();

    bool operator==(const MapEdit&) const = default;

private:
    void take_header(const assets::MapHeader& header);
    // take_header, then theme 0 of the version the editor had, the last word
    // and the version 0, as the editor takes a .CUS, an .IMG or a .DAT.
    void take_header_theme_zero(const assets::MapHeader& header);
    void take_picture(assets::PalettedPicture&& loaded);
    // source_ written again after a change to the map.
    void changed();

    assets::MapHeader map_;
    std::optional<assets::MapPicture> picture_;
    // A colour map's PNG less its header, deflated once as it loads.
    std::optional<assets::MapPngImage> image_;
    // The map as the app asks for it every frame, kept until it changes.
    MatchMapSource source_;
};

}  // namespace wh::game

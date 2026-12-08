// SPDX-License-Identifier: GPL-3.0-or-later
// wh::renderer::match_view's own pictures for a match's text, the way WA.exe
// makes its text objects, each sized as the game sizes them (text_image_size):
// - the manager's: the turn clock's eight texts and its 56 by 42 box,
// the board's line and
//   the replay clock;
// - each team's on the panel: its name and its 128-pixel bar a line of its
//   font high;
// - each object's own, made the first time it is drawn: a mine's fuse,
// a shot's fuse and distance, a crate's contents,
//   distance and timer;
// - the teams': the utilities' strip (226 by 30) and the ready
//   prompt's text (kind 19 in style 2), made with the match;
// - each score popup's own (kind 4 in the popup's face), made the
//   first time it is drawn.
// It is also the renderer::ImageSource the frame's records name them by.
#pragma once

#include <wh/renderer/driver/sources.hh>
#include <wh/renderer/list/image_id.hh>
#include <wh/renderer/match_view/effects/score_popup.hh>
#include <wh/renderer/match_view/hud/board.hh>
#include <wh/renderer/match_view/hud/team_panel.hh>
#include <wh/renderer/match_view/hud/turn_timer.hh>
#include <wh/renderer/match_view/objects/object_picture_store.hh>
#include <wh/renderer/match_view/objects/object_view.hh>
#include <wh/renderer/match_view/teams/team_binding.hh>
#include <wh/renderer/match_view/text/font_driver.hh>
#include <wh/renderer/match_view/text/text_image.hh>
#include <wh/renderer/match_view/weapons/projectile_draw.hh>
#include <wh/renderer/raster/image_view.hh>
#include <wh/renderer/raster/indexed_surface.hh>
#include <wh/sim/stage/object_id.hh>

#include <array>
#include <cstdint>
#include <expected>
#include <map>
#include <memory>
#include <optional>
#include <vector>

namespace wh::renderer::match_view {

class MatchTextPictures final : public TurnTimerPictures,
                                public BoardPictures,
                                public TeamPanelPictures,
                                public ObjectPictureStore,
                                public PopupPictureStore,
                                public TeamPictures,
                                public renderer::ImageSource {
public:
    // The pictures of a match on a surface `surface_width` wide, in the larger
    // text when the frontend asks for it, with the burning bars' two flame
    // pictures (recoloured).
    [[nodiscard]] static std::expected<std::unique_ptr<MatchTextPictures>, TextSizeError> make(
        FontTextDriver& fonts, std::int32_t surface_width, bool large_text,
        std::array<std::optional<renderer::ImageView>, 2> flames = {});

    MatchTextPictures(const MatchTextPictures&) = delete;
    MatchTextPictures& operator=(const MatchTextPictures&) = delete;
    MatchTextPictures(MatchTextPictures&&) = delete;
    MatchTextPictures& operator=(MatchTextPictures&&) = delete;
    ~MatchTextPictures() override;

    // TurnTimerPictures.
    [[nodiscard]] std::expected<TextResult, TextImageError> render(TimerText text, const TextRequest& request) override;

    [[nodiscard]] renderer::IndexedSurface& box() override { return box_; }

    [[nodiscard]] renderer::ImageId box_image() const override { return box_id_; }

    // BoardPictures.
    [[nodiscard]] std::expected<TextResult, TextImageError> render(LineText text, const TextRequest& request) override;
    void restart(LineText text) override;
    // TeamPanelPictures.
    [[nodiscard]] std::expected<TextResult, TextImageError> name(std::int32_t team,
                                                                 const TextRequest& request) override;
    [[nodiscard]] renderer::IndexedSurface& bar(std::int32_t team) override;
    [[nodiscard]] renderer::ImageId bar_image(std::int32_t team) const override;
    [[nodiscard]] std::optional<renderer::ImageView> flames(std::int32_t which) override;
    // ObjectPictureStore.
    [[nodiscard]] ObjectPictures& objects(sim::ObjectId id) override;
    [[nodiscard]] ProjectilePictures& projectiles(sim::ObjectId id) override;
    [[nodiscard]] WormPictures& worms(sim::ObjectId id) override;
    void forget(sim::ObjectId id) override;
    // PopupPictureStore.
    [[nodiscard]] PopupPicture& popup(std::uint32_t picture, std::int32_t face) override;
    void forget_popup(std::uint32_t picture) override;
    // TeamPictures.
    [[nodiscard]] std::expected<TextResult, TextImageError> render(const TextRequest& request) override;

    [[nodiscard]] renderer::IndexedSurface& strip() override { return strip_; }

    [[nodiscard]] renderer::ImageId strip_image() const override { return strip_id_; }

    // renderer::ImageSource.
    [[nodiscard]] std::optional<renderer::ImageView> find(renderer::ImageId image) const override;

    // The objects whose pictures are kept, and the popups'.
    [[nodiscard]] std::size_t kept_objects() const { return own_.size(); }

    [[nodiscard]] std::size_t kept_popups() const { return popups_.size(); }

private:
    // A text picture and the two numbers records name it by.
    struct Text {
        std::unique_ptr<TextImage> image;
        renderer::ImageId opaque{};
        renderer::ImageId faded{};
    };

    struct Bar {
        std::unique_ptr<renderer::IndexedSurface> surface;
        renderer::ImageId image{};
    };
    class Own;
    class Popup;

    MatchTextPictures(FontTextDriver& fonts, std::int32_t surface_width, std::int32_t style,
                      std::array<std::optional<renderer::ImageView>, 2> flames);
    // A text picture for `kind` in `style`, numbered next.
    [[nodiscard]] std::expected<Text, TextSizeError> made(std::int32_t kind, std::int32_t style);
    [[nodiscard]] renderer::ImageId next_image();
    [[nodiscard]] Own& own(sim::ObjectId id);

    FontTextDriver* fonts_;
    std::int32_t surface_width_;
    std::int32_t style_;  // 2 with the larger text, else 1
    std::array<std::optional<renderer::ImageView>, 2> flames_;
    std::uint32_t next_image_ = 1;
    std::vector<Text> timer_;
    renderer::IndexedSurface box_;
    renderer::ImageId box_id_{};
    std::vector<Text> board_;
    std::vector<Text> names_;
    std::vector<Bar> bars_;
    std::vector<Text> ready_;
    renderer::IndexedSurface strip_;
    renderer::ImageId strip_id_{};
    std::map<sim::ObjectId, std::unique_ptr<Own>> own_;
    std::map<std::uint32_t, std::unique_ptr<Popup>> popups_;
};

}  // namespace wh::renderer::match_view

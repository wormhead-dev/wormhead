// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <resources/match_language.hh>
#include <resources/panel_picture.hh>
#include <world/chat_panel.hh>

#include <wh/assets/load_step.hh>
#include <wh/assets/text/font.hh>
#include <wh/controls/engine/chat_line.hh>
#include <wh/controls/focus/focus_stack.hh>
#include <wh/controls/panel/weapon_panel.hh>
#include <wh/filesystem/game_folder.hh>
#include <wh/renderer/art/match_art.hh>
#include <wh/renderer/driver/sources.hh>
#include <wh/renderer/list/image_id.hh>
#include <wh/renderer/match_view/hud/pause_menu.hh>
#include <wh/renderer/match_view/hud/weapon_panel.hh>
#include <wh/renderer/match_view/match_view.hh>
#include <wh/renderer/match_view/teams/team_draw.hh>
#include <wh/renderer/match_view/text/font_driver.hh>
#include <wh/renderer/match_view/text/match_text_pictures.hh>
#include <wh/renderer/raster/image_view.hh>
#include <wh/renderer/raster/indexed_surface.hh>
#include <wh/sim/state/match_state.hh>
#include <wh/sim/state/settings_block.hh>

#include <cstdint>
#include <expected>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace wh::game {

// Everything a match is drawn with, loaded once from the game's files and
// kept while it's shown: its art, its words, the text pictures the match
// view writes the words into, the wind bar and the weapon panel's picture.
// The match view takes them each frame (for_frame); the renderer finds each
// by its number (find).
class MatchResources final : public renderer::ImageSource {
public:
    // The resources of the match set up with `settings` on the land
    // `land_dat`, for a screen `width` pixels wide, worded in `language`.
    // `step` hears the steps of the loading the art makes
    // (renderer::build_match_art).
    [[nodiscard]] static std::expected<std::unique_ptr<MatchResources>, std::string> load(
        const filesystem::GameFolder& folder, std::string_view language, std::vector<std::uint8_t>&& land_dat,
        const sim::SettingsBlock& settings, std::int32_t width, const assets::LoadStep& step = {});

    // Its parts point at each other.
    MatchResources(const MatchResources&) = delete;
    MatchResources& operator=(const MatchResources&) = delete;
    MatchResources(MatchResources&&) = delete;
    MatchResources& operator=(MatchResources&&) = delete;
    ~MatchResources() override;

    // The match is played again from its start: its text pictures are made
    // again, as the reload makes its manager's and its objects' text objects
    // again. Kept as they were when they don't make.
    [[nodiscard]] std::expected<void, std::string> start_over();

    [[nodiscard]] const renderer::MatchArt& art() const;

    [[nodiscard]] MatchLanguage& language();

    // The sky gradient's left column, which the match view's banded sky reads.
    [[nodiscard]] std::span<const std::uint8_t> sky_column() const;

    // A private copy for the recording stage: the immutable art, words and
    // sky gradient are shared; the text pictures, weapon panel's picture,
    // Escape menu and chat panel are this copy's own, so running the private
    // match never changes the real match's picture.
    [[nodiscard]] std::expected<std::unique_ptr<MatchResources>, std::string> clone_for_stage(
        const sim::SettingsBlock& settings, const controls::ChatLine& chat, std::int32_t width, std::int32_t height);

    // What the match view draws a frame with.
    [[nodiscard]] renderer::match_view::MatchPictures for_frame();

    // Font 15's line, which the weapon panel's height counts; 0 without it.
    [[nodiscard]] std::int32_t panel_line_height() const;

    // The weapon panel's picture after a frame's keys (PanelPicture::follow).
    [[nodiscard]] std::optional<renderer::match_view::WeaponPanelError> follow_panel(
        const sim::MatchState& match, controls::WeaponPanel& panel, const controls::FocusStack& pointer);

    // What the frame draws of the weapon panel; none before it was followed.
    [[nodiscard]] std::optional<renderer::match_view::WeaponPanelScene> panel_scene() const;

    // The panel's slide target, which the teams' strips slide by.
    [[nodiscard]] std::int32_t panel_slide_target() const { return panel_->slide_target(); }

    // The Escape menu's pictures and choices, and its words in the match's
    // language.
    [[nodiscard]] renderer::match_view::PauseMenu& pause_menu() { return *pause_menu_; }

    [[nodiscard]] const renderer::match_view::PauseMenuWords& pause_menu_words() const { return pause_words_; }

    // The fonts the menu's words are written in.
    [[nodiscard]] renderer::match_view::FontTextDriver& fonts() { return fonts_; }

    // The chat panel of a match this machine plays, from `chat` as the match
    // set it up, for a screen of the size; `settings` outlive it.
    void show_chat(const controls::ChatLine& chat, const sim::SettingsBlock& settings, std::int32_t width,
                   std::int32_t height);

    // The chat panel, none while a recording plays.
    [[nodiscard]] ChatPanel* chat() { return chat_.get(); }

    [[nodiscard]] std::optional<renderer::ImageView> find(renderer::ImageId image) const override;

private:
    struct Shared;
    MatchResources(renderer::MatchArt&& art, const filesystem::GameFolder& folder, std::string_view language,
                   const sim::SettingsBlock& settings);
    MatchResources(std::shared_ptr<Shared> shared, const sim::SettingsBlock& settings, const MatchResources* other);

    std::shared_ptr<Shared> shared_;
    std::vector<const assets::Font*> font_list_;
    renderer::match_view::FontTextDriver fonts_;
    std::unique_ptr<renderer::match_view::MatchTextPictures> text_;
    // The width the text pictures are made for.
    std::int32_t text_width_ = 0;
    renderer::IndexedSurface wind_bar_;
    std::vector<std::optional<renderer::ImageView>> weapon_icons_;
    renderer::match_view::StripIcons strip_icons_;
    std::vector<renderer::match_view::TargetPicture> targets_;
    std::unique_ptr<PanelPicture> panel_;
    std::unique_ptr<renderer::match_view::PauseMenu> pause_menu_;
    renderer::match_view::PauseMenuWords pause_words_;
    std::unique_ptr<ChatPanel> chat_;
};

}  // namespace wh::game

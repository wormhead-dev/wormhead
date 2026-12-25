// SPDX-License-Identifier: GPL-3.0-or-later
#include <resources/match_resources.hh>

#include <resources/art_files.hh>
#include <resources/art_pictures.hh>
#include <resources/panel_picture.hh>
#include <resources/team_pictures.hh>
#include <world/chat_panel.hh>

#include <wh/assets/pictures/image.hh>
#include <wh/assets/text/font.hh>
#include <wh/controls/engine/chat_line.hh>
#include <wh/controls/focus/focus_stack.hh>
#include <wh/controls/panel/weapon_panel.hh>
#include <wh/filesystem/game_folder.hh>
#include <wh/ids/weapon.hh>
#include <wh/math/fixed.hh>
#include <wh/renderer/art/hud_art.hh>
#include <wh/renderer/art/land_art.hh>
#include <wh/renderer/art/match_art.hh>
#include <wh/renderer/art/match_fonts.hh>
#include <wh/renderer/art/match_sprites.hh>
#include <wh/renderer/art/sky_gradient.hh>
#include <wh/renderer/art/ui_palette.hh>
#include <wh/renderer/list/image_id.hh>
#include <wh/renderer/match_view/hud/pause_menu.hh>
#include <wh/renderer/match_view/hud/weapon_panel.hh>
#include <wh/renderer/match_view/match_view.hh>
#include <wh/renderer/match_view/teams/team_draw.hh>
#include <wh/renderer/match_view/text/font_driver.hh>
#include <wh/renderer/match_view/text/match_text_pictures.hh>
#include <wh/renderer/raster/image_view.hh>
#include <wh/sim/setup/version_compat_flags.hh>
#include <wh/sim/state/match_state.hh>
#include <wh/sim/state/settings_block.hh>

#include <cstddef>
#include <cstdint>
#include <expected>
#include <format>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

namespace wh::game {

namespace {

namespace match_view = renderer::match_view;

// The teams' strip shows the utilities, the weapon kinds from this one on.
constexpr std::size_t FIRST_UTILITY = ids::weapon_index(ids::Weapon::LOWGRAVITY);
// Every team's bar is as high as the first's.
constexpr std::int32_t FIRST_TEAM = 1;
// The weapon panel's font.
constexpr std::int32_t PANEL_FONT = 15;
// The UI palette's entries the Escape menu draws in.
constexpr std::size_t MENU_BACKDROP = 8;
constexpr std::size_t MENU_LINES = 7;
constexpr std::size_t MENU_CONFIRM_LINES = 4;
constexpr std::size_t MENU_POINTED = 1;

// Why the art doesn't build, in words.
struct ArtProblem {
    std::int32_t logic_version;

    [[nodiscard]] std::string operator()(renderer::MatchArtProblem problem) const {
        switch (problem) {
        case renderer::MatchArtProblem::SECONDARY_ARCHIVE_NEEDED:
            return std::format("logic version {} draws from the GfxC archive; replays that old aren't supported",
                               logic_version);
        case renderer::MatchArtProblem::FILL_MISSING:
            return "Water.dir has no fill.img";
        case renderer::MatchArtProblem::TOO_MANY_TEAMS:
            break;
        }

        return "it has too many teams";
    }

    [[nodiscard]] std::string operator()(const renderer::SpriteLoadFailure& sprite) const {
        return std::format("sprite {} doesn't read", sprite.id);
    }

    [[nodiscard]] std::string operator()(const renderer::FontLoadFailure& font) const {
        return std::format("font {} doesn't read", font.id);
    }

    [[nodiscard]] std::string operator()(renderer::LandArtError land) const {
        switch (land) {
        case renderer::LandArtError::LAND_UNREADABLE:
            return "the land doesn't read";
        case renderer::LandArtError::SOIL_MISSING:
            return "the theme's soil or grass doesn't read";
        case renderer::LandArtError::LEVEL_ARCHIVE_MISSING:
            break;
        }

        return "the theme's Level.dir is missing";
    }
};

std::string text_problem(match_view::TextSizeError problem, std::int32_t width) {
    if (problem == match_view::TextSizeError::NO_SURFACE) {
        return std::format("the match's text doesn't fit a screen {} wide", width);
    }

    return "the game's files have no font for the match's text";
}

std::vector<const assets::Font*> font_list(const renderer::FontTable& fonts) {
    std::vector<const assets::Font*> list;
    for (const auto& font : fonts) {
        list.push_back(font ? &*font : nullptr);
    }

    return list;
}

// The gradient's left column: of the picture in the sprites' colours when
// the art has it, else of the one the sky draws.
std::vector<std::uint8_t> left_column(const renderer::SkyGradient& sky) {
    const std::optional<assets::Image>& picture = sky.source ? sky.source : sky.picture;
    std::vector<std::uint8_t> column;
    if (picture) {
        for (std::int32_t row = 0; row < picture->height; ++row) {
            column.push_back(picture->pixel(0, row));
        }
    }

    return column;
}

std::optional<renderer::ImageView> low_icon(const renderer::WeaponIconPictures& weapon) {
    return weapon.low ? std::optional(renderer::view_of(*weapon.low)) : std::nullopt;
}

// The weapons' small icons by kind, which pop up over a worm.
std::vector<std::optional<renderer::ImageView>> weapon_icons(const renderer::PanelArt& panel) {
    std::vector<std::optional<renderer::ImageView>> icons;
    icons.reserve(panel.weapons.size());
    for (const renderer::WeaponIconPictures& weapon : panel.weapons) {
        icons.push_back(low_icon(weapon));
    }

    return icons;
}

match_view::StripIcons strip_icons(const renderer::PanelArt& panel) {
    match_view::StripIcons icons{};
    for (std::size_t utility = 0; utility < icons.size() && FIRST_UTILITY + utility < panel.weapons.size(); ++utility) {
        icons.at(utility) = low_icon(panel.weapons.at(FIRST_UTILITY + utility));
    }

    return icons;
}

// The cursor's target pictures with their sizes; one the art lacks is empty.
std::vector<match_view::TargetPicture> target_pictures(const renderer::MatchArt& art) {
    std::vector<match_view::TargetPicture> targets;
    for (std::uint32_t target = 0; target < TARGET_PICTURE_COUNT; ++target) {
        const renderer::ImageId image = art_picture_id(ArtPicture::FIRST_TARGET, target);
        const auto picture = art_picture(art, image);
        targets.push_back(
            picture ? match_view::TargetPicture{.image = image, .width = picture->width, .height = picture->height}
                    : match_view::TargetPicture{});
    }

    return targets;
}

match_view::PauseMenuColours pause_menu_colours(const renderer::UiPalette& ui) {
    return {.backdrop = ui.at(MENU_BACKDROP),
            .lines = ui.at(MENU_LINES),
            .confirm_lines = ui.at(MENU_CONFIRM_LINES),
            .pointed = ui.at(MENU_POINTED)};
}

renderer::IndexedSurface copied_surface(const renderer::IndexedSurface& surface) {
    renderer::IndexedSurface copy(surface.width(), surface.height());
    std::ranges::copy(surface.pixels(), copy.bytes().begin());
    copy.set_clip(surface.clip());
    return copy;
}

PanelPictureLook panel_look(const renderer::MatchArt& art, MatchLanguage& language, std::int32_t line_height) {
    return {.ui = art.ui,
            .sprites = &art.banks.sprites,
            .art = &art.panel,
            .util_label = language.util_label(),
            .weapon_names = language.weapon_names(),
            .line_height = line_height};
}

}  // namespace

struct MatchResources::Shared {
    Shared(renderer::MatchArt&& built, const filesystem::GameFolder& folder, std::string_view language_name,
           std::int32_t logic_version)
        : art(std::move(built))
        , language(folder, language_name, logic_version)
        , sky_column(left_column(art.sky)) {}

    renderer::MatchArt art;
    MatchLanguage language;
    std::vector<std::uint8_t> sky_column;
};

MatchResources::MatchResources(renderer::MatchArt&& art, const filesystem::GameFolder& folder,
                               std::string_view language, const sim::SettingsBlock& settings)
    : shared_(std::make_shared<Shared>(std::move(art), folder, language, settings.logic_version))
    , font_list_(font_list(shared_->art.fonts))
    , fonts_(font_list_)
    , wind_bar_(shared_->art.panel.wind_bar.width, shared_->art.panel.wind_bar.height)
    , weapon_icons_(weapon_icons(shared_->art.panel))
    , strip_icons_(strip_icons(shared_->art.panel))
    , targets_(target_pictures(shared_->art))
    , panel_(std::make_unique<PanelPicture>(panel_look(shared_->art, shared_->language, panel_line_height())))
    , pause_menu_(std::make_unique<match_view::PauseMenu>(pause_menu_colours(shared_->art.ui), math::Fixed::ONE_RAW))
    , pause_words_(shared_->language.pause_menu_words(settings.rounds_to_win)) {}

MatchResources::MatchResources(std::shared_ptr<Shared> shared, const sim::SettingsBlock& settings,
                               const MatchResources* other)
    : shared_(std::move(shared))
    , font_list_(font_list(shared_->art.fonts))
    , fonts_(font_list_)
    , wind_bar_(copied_surface(other->wind_bar_))
    , weapon_icons_(other->weapon_icons_)
    , strip_icons_(other->strip_icons_)
    , targets_(other->targets_)
    , panel_(std::make_unique<PanelPicture>(*other->panel_))
    , pause_menu_(
          std::make_unique<match_view::PauseMenu>(pause_menu_colours(shared_->art.ui), other->pause_menu_->volume()))
    , pause_words_(shared_->language.pause_menu_words(settings.rounds_to_win)) {}

MatchResources::~MatchResources() = default;

const renderer::MatchArt& MatchResources::art() const { return shared_->art; }

MatchLanguage& MatchResources::language() { return shared_->language; }

std::span<const std::uint8_t> MatchResources::sky_column() const { return shared_->sky_column; }

std::expected<std::unique_ptr<MatchResources>, std::string> MatchResources::clone_for_stage(
    const sim::SettingsBlock& settings, const controls::ChatLine& chat, std::int32_t width, std::int32_t height) {
    std::unique_ptr<MatchResources> copy(new MatchResources(shared_, settings, this));
    auto text = match_view::MatchTextPictures::make(copy->fonts_, width, false);
    if (!text) {
        return std::unexpected(text_problem(text.error(), width));
    }

    copy->text_ = std::move(*text);
    copy->text_width_ = width;
    if (chat_.get() != nullptr) {
        copy->show_chat(chat, settings, width, height);
    }

    return copy;
}

std::expected<std::unique_ptr<MatchResources>, std::string> MatchResources::load(
    const filesystem::GameFolder& folder, std::string_view language, std::vector<std::uint8_t>&& land_dat,
    const sim::SettingsBlock& settings, std::int32_t width, const assets::LoadStep& step) {
    auto files = ArtFiles::open(folder, std::move(land_dat));
    if (!files) {
        return std::unexpected(std::move(files).error());
    }

    // The art keeps nothing of the files, nor of the teams' pictures in the
    // settings.
    const auto teams = team_pictures(settings);
    auto art = renderer::build_match_art(
        files->files(teams),
        {.logic_version = settings.logic_version,
         .local_build_560_to_1130 = sim::setup::version_compat_flags(settings).local_build_560_to_1130},
        step);
    if (!art) {
        return std::unexpected(std::format("the match's art doesn't build: {}",
                                           std::visit(ArtProblem{settings.logic_version}, art.error())));
    }

    std::unique_ptr<MatchResources> resources(new MatchResources(std::move(*art), folder, language, settings));
    auto text = match_view::MatchTextPictures::make(resources->fonts_, width, false);
    if (!text) {
        return std::unexpected(text_problem(text.error(), width));
    }

    resources->text_ = std::move(*text);
    resources->text_width_ = width;
    return resources;
}

std::expected<void, std::string> MatchResources::start_over() {
    auto text = match_view::MatchTextPictures::make(fonts_, text_width_, false);
    if (!text) {
        return std::unexpected(text_problem(text.error(), text_width_));
    }

    text_ = std::move(*text);
    return {};
}

match_view::MatchPictures MatchResources::for_frame() {
    match_view::MatchPictures pictures{.timer = *text_,
                                       .board = *text_,
                                       .panel = *text_,
                                       .per_object = *text_,
                                       .popups = *text_,
                                       .teams = *text_,
                                       .wind_bar = wind_bar_,
                                       .wind_bar_image = art_picture_id(ArtPicture::WIND_BAR),
                                       .left_arrows = {},
                                       .right_arrows = {},
                                       .flags = {},
                                       // A team's bar is a row higher than its name's line.
                                       .name_line_height = text_->bar(FIRST_TEAM).height() - 1,
                                       .graves = {},
                                       .weapon_icons = weapon_icons_,
                                       .strip_icons = strip_icons_,
                                       .target_pictures = targets_};
    if (shared_->art.panel.wind_left) {
        pictures.left_arrows = renderer::view_of(*shared_->art.panel.wind_left);
    }

    if (shared_->art.panel.wind_right) {
        pictures.right_arrows = renderer::view_of(*shared_->art.panel.wind_right);
    }

    for (std::uint32_t team = 0; team < renderer::MAX_TEAMS; ++team) {
        if (shared_->art.flags.at(team)) {
            pictures.flags.at(team) = art_picture_id(ArtPicture::FIRST_FLAG, team);
        }

        if (!shared_->art.graves.at(team)) {
            continue;
        }

        for (const std::uint32_t which : {STANDING_GRAVE, DROWNED_GRAVE}) {
            pictures.graves.at(team).at(which) = {
                .image = art_picture_id(ArtPicture::FIRST_GRAVE, (GRAVES_PER_TEAM * team) + which),
                .width = renderer::GRAVE_WIDTH,
                .height = renderer::GRAVE_HEIGHT};
        }
    }

    return pictures;
}

std::int32_t MatchResources::panel_line_height() const {
    const assets::Font* const font = fonts_.font(PANEL_FONT);
    return font != nullptr ? font->line_height() : 0;
}

std::optional<match_view::WeaponPanelError> MatchResources::follow_panel(const sim::MatchState& match,
                                                                         controls::WeaponPanel& panel,
                                                                         const controls::FocusStack& pointer) {
    return panel_->follow(match, panel, pointer, fonts_);
}

std::optional<match_view::WeaponPanelScene> MatchResources::panel_scene() const {
    return panel_->scene(art_picture_id(ArtPicture::WEAPON_PANEL));
}

void MatchResources::show_chat(const controls::ChatLine& chat, const sim::SettingsBlock& settings, std::int32_t width,
                               std::int32_t height) {
    chat_ = std::make_unique<ChatPanel>(
        ChatPanelLook{.screen_width = width, .screen_height = height, .ui = shared_->art.ui}, chat, settings, fonts_,
        shared_->language);
}

std::optional<renderer::ImageView> MatchResources::find(renderer::ImageId image) const {
    if (image == art_picture_id(ArtPicture::WIND_BAR)) {
        return wind_bar_.view();
    }

    if (image == art_picture_id(ArtPicture::WEAPON_PANEL)) {
        return panel_->picture().view();
    }

    if (image == art_picture_id(ArtPicture::PAUSE_MENU)) {
        return pause_menu_->menu_picture().view();
    }

    if (image == art_picture_id(ArtPicture::PAUSE_CONFIRMATION)) {
        return pause_menu_->confirmation_picture().view();
    }

    if (image == art_picture_id(ArtPicture::CHAT_BAND)) {
        return chat_ ? std::optional(chat_->band().view()) : std::nullopt;
    }

    if (std::to_underlying(image) < std::to_underlying(ArtPicture::SKY)) {
        return text_->find(image);
    }

    return art_picture(shared_->art, image);
}

}  // namespace wh::game

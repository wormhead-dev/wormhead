// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/renderer/match_view/text/match_text_pictures.hh>

#include <cstddef>
#include <utility>

namespace wh::renderer::match_view {

namespace {

// Each turn clock text's kind and style, in TimerText's order.
struct Made {
    std::int32_t kind;
    std::int32_t style;
};

constexpr std::array<Made, 8> TIMER_TEXTS{{{11, 1}, {3, 3}, {2, 3}, {5, 1}, {2, 1}, {5, 4}, {11, 1}, {10, 1}}};
// The board's line (1280 pixels), the replay clock, and WORMHEAD's HUD line of
// up to 32 characters.
constexpr std::array<Made, 3> BOARD_TEXTS{{{-1280, 2}, {8, 4}, {32, 2}}};
constexpr std::int32_t BOX_WIDTH = 56;
constexpr std::int32_t BOX_HEIGHT = 42;
// A name of 16 characters, a bar 128 wide.
constexpr std::int32_t NAME_KIND = 16;
constexpr std::int32_t BAR_WIDTH = 128;
constexpr std::size_t TEAMS = 6;
constexpr std::int32_t SMALL_STYLE = 1;
constexpr std::int32_t LARGE_STYLE = 2;
// The objects' own texts' kinds: a mine's fuse, a crate's contents, distance
// and timer, in ObjectText's order; a shot's fuse and distance, in
// ProjectileText's.
constexpr std::array<std::int32_t, 4> OBJECT_KINDS{4, 10, 3, 2};
constexpr std::array<std::int32_t, 2> SHOT_KINDS{5, 3};
// A worm's texts, in WormText's order, and its icon box (the full 28 and a
// pixel each side).
constexpr std::array<std::int32_t, 5> WORM_KINDS{16, 16, 3, 4, 4};
constexpr std::int32_t ICON_BOX_SIDE = 30;
// The ready prompt's text object.
constexpr Made READY_MADE{19, 2};
// A score popup's text object.
constexpr std::int32_t POPUP_KIND = 4;

}  // namespace

namespace {

// A text's opaque or faded picture, if `image` names one of them.
template <typename TextPicture>
std::optional<renderer::ImageView> view_of(const TextPicture& text, renderer::ImageId image) {
    if (image == text.opaque) {
        return text.image->opaque().view();
    }

    if (image == text.faded && text.image->faded()) {
        return text.image->faded()->view();
    }

    return std::nullopt;
}

}  // namespace

// One object's own pictures, made the first time each is drawn.
class MatchTextPictures::Own final : public ObjectPictures, public ProjectilePictures, public WormPictures {
public:
    explicit Own(MatchTextPictures& owner) : owner_(&owner) {}

    std::expected<TextResult, TextImageError> render(ObjectText which, const TextRequest& request) override {
        return drawn(static_cast<std::size_t>(which), OBJECT_KINDS.at(static_cast<std::size_t>(which)), request);
    }

    std::expected<TextResult, TextImageError> render(ProjectileText which, const TextRequest& request) override {
        return drawn(OBJECT_KINDS.size() + static_cast<std::size_t>(which),
                     SHOT_KINDS.at(static_cast<std::size_t>(which)), request);
    }

    std::expected<TextResult, TextImageError> render(WormText which, const TextRequest& request) override {
        return drawn(OBJECT_KINDS.size() + SHOT_KINDS.size() + static_cast<std::size_t>(which),
                     WORM_KINDS.at(static_cast<std::size_t>(which)), request);
    }

    renderer::IndexedSurface& icon_box() override {
        made_box();
        return *box_;
    }

    renderer::ImageId icon_box_image() override {
        made_box();
        return box_image_;
    }

    [[nodiscard]] std::optional<renderer::ImageView> find(renderer::ImageId image) const {
        for (const auto& [key, text] : texts_) {
            if (auto found = view_of(text, image)) {
                return found;
            }
        }

        if (box_ && image == box_image_) {
            return box_->view();
        }

        return std::nullopt;
    }

private:
    void made_box() {
        if (box_) {
            return;
        }

        box_ = std::make_unique<renderer::IndexedSurface>(ICON_BOX_SIDE, ICON_BOX_SIDE);
        box_image_ = owner_->next_image();
    }

    std::expected<TextResult, TextImageError> drawn(std::size_t key, std::int32_t kind, const TextRequest& request) {
        auto found = texts_.find(key);

        // make() found the style's first font and a surface, so it is made.
        if (found == texts_.end()) {
            found = texts_.emplace(key, owner_->made(kind, owner_->style_).value()).first;
        }

        return found->second.image->render(request, *owner_->fonts_);
    }

    MatchTextPictures* owner_;
    std::map<std::size_t, Text> texts_;
    std::unique_ptr<renderer::IndexedSurface> box_;
    renderer::ImageId box_image_{};
};

// A score popup's own text, made the first time it is drawn: a face whose
// text cannot be sized is refused as WA.exe's font table would read past
// its end, or as the font it lacks.
class MatchTextPictures::Popup final : public PopupPicture {
public:
    Popup(MatchTextPictures& owner, std::int32_t face) : owner_(&owner), face_(face) {}

    std::expected<TextResult, TextImageError> render(const TextRequest& request) override {
        if (!text_) {
            auto made = owner_->made(POPUP_KIND, face_);
            if (!made) {
                return std::unexpected(made.error() == TextSizeError::STYLE_OUT_OF_TABLE
                                           ? TextImageError::FONT_SLOT_OUT_OF_TABLE
                                           : TextImageError::NO_FONT);
            }

            text_ = std::move(*made);
        }

        return text_->image->render(request, *owner_->fonts_);
    }

    [[nodiscard]] std::optional<renderer::ImageView> find(renderer::ImageId image) const {
        return text_ ? view_of(*text_, image) : std::nullopt;
    }

private:
    MatchTextPictures* owner_;
    std::int32_t face_;
    std::optional<Text> text_;
};

MatchTextPictures::MatchTextPictures(FontTextDriver& fonts, std::int32_t surface_width, std::int32_t style,
                                     std::array<std::optional<renderer::ImageView>, 2> flames)
    : fonts_(&fonts)
    , surface_width_(surface_width)
    , style_(style)
    , flames_(flames)
    , box_(BOX_WIDTH, BOX_HEIGHT)
    , strip_(STRIP_WIDTH, STRIP_HEIGHT) {}

std::expected<std::unique_ptr<MatchTextPictures>, TextSizeError> MatchTextPictures::make(
    FontTextDriver& fonts, std::int32_t surface_width, bool large_text,
    std::array<std::optional<renderer::ImageView>, 2> flames) {
    const std::int32_t style = large_text ? LARGE_STYLE : SMALL_STYLE;
    // The panel measures a space in the style's first font: its line height,
    // and the bar a pixel taller.
    const assets::Font* const face = fonts.font(TEXT_FONTS.at(static_cast<std::size_t>(style) * TEXT_SLOTS));
    if (face == nullptr) {
        return std::unexpected(TextSizeError::NO_FONT);
    }

    std::unique_ptr<MatchTextPictures> pictures(new MatchTextPictures(fonts, surface_width, style, flames));

    for (const Made& text : TIMER_TEXTS) {
        auto made = pictures->made(text.kind, text.style);
        if (!made) {
            return std::unexpected(made.error());
        }

        pictures->timer_.push_back(std::move(*made));
    }

    pictures->box_id_ = pictures->next_image();

    for (const Made& text : BOARD_TEXTS) {
        auto made = pictures->made(text.kind, text.style);
        if (!made) {
            return std::unexpected(made.error());
        }

        pictures->board_.push_back(std::move(*made));
    }

    for (std::size_t team = 0; team < TEAMS; ++team) {
        // The style's first font and the surface are known good by now.
        pictures->names_.push_back(pictures->made(NAME_KIND, style).value());
        pictures->bars_.push_back(
            {.surface = std::make_unique<renderer::IndexedSurface>(BAR_WIDTH, face->line_height() + 1),
             .image = pictures->next_image()});
    }

    // Style 2's font and the surface are known good by the board's texts.
    pictures->ready_.push_back(pictures->made(READY_MADE.kind, READY_MADE.style).value());
    pictures->strip_id_ = pictures->next_image();
    return pictures;
}

MatchTextPictures::~MatchTextPictures() = default;

renderer::ImageId MatchTextPictures::next_image() { return renderer::ImageId{next_image_++}; }

std::expected<MatchTextPictures::Text, TextSizeError> MatchTextPictures::made(std::int32_t kind, std::int32_t style) {
    const auto size = text_image_size(*fonts_, kind, style, surface_width_);
    if (!size) {
        return std::unexpected(size.error());
    }

    const renderer::ImageId opaque = next_image();
    const renderer::ImageId faded = next_image();
    return Text{.image = std::make_unique<TextImage>(size->width, size->height, style, opaque, faded),
                .opaque = opaque,
                .faded = faded};
}

std::expected<TextResult, TextImageError> MatchTextPictures::render(TimerText text, const TextRequest& request) {
    return timer_.at(static_cast<std::size_t>(text)).image->render(request, *fonts_);
}

std::expected<TextResult, TextImageError> MatchTextPictures::render(LineText text, const TextRequest& request) {
    return board_.at(static_cast<std::size_t>(text)).image->render(request, *fonts_);
}

void MatchTextPictures::restart(LineText text) { board_.at(static_cast<std::size_t>(text)).image->restart(); }

std::expected<TextResult, TextImageError> MatchTextPictures::render(const TextRequest& request) {
    return ready_.front().image->render(request, *fonts_);
}

std::expected<TextResult, TextImageError> MatchTextPictures::name(std::int32_t team, const TextRequest& request) {
    return names_.at(static_cast<std::size_t>(team - 1)).image->render(request, *fonts_);
}

renderer::IndexedSurface& MatchTextPictures::bar(std::int32_t team) {
    return *bars_.at(static_cast<std::size_t>(team - 1)).surface;
}

renderer::ImageId MatchTextPictures::bar_image(std::int32_t team) const {
    return bars_.at(static_cast<std::size_t>(team - 1)).image;
}

std::optional<renderer::ImageView> MatchTextPictures::flames(std::int32_t which) {
    return flames_.at(static_cast<std::size_t>(which));
}

MatchTextPictures::Own& MatchTextPictures::own(sim::ObjectId id) {
    auto& slot = own_[id];
    if (!slot) {
        slot = std::make_unique<Own>(*this);
    }

    return *slot;
}

ObjectPictures& MatchTextPictures::objects(sim::ObjectId id) { return own(id); }

ProjectilePictures& MatchTextPictures::projectiles(sim::ObjectId id) { return own(id); }

WormPictures& MatchTextPictures::worms(sim::ObjectId id) { return own(id); }

void MatchTextPictures::forget(sim::ObjectId id) { own_.erase(id); }

PopupPicture& MatchTextPictures::popup(std::uint32_t picture, std::int32_t face) {
    auto& slot = popups_[picture];
    if (!slot) {
        slot = std::make_unique<Popup>(*this, face);
    }

    return *slot;
}

void MatchTextPictures::forget_popup(std::uint32_t picture) { popups_.erase(picture); }

std::optional<renderer::ImageView> MatchTextPictures::find(renderer::ImageId image) const {
    for (const auto* texts : {&timer_, &board_, &names_, &ready_}) {
        for (const Text& text : *texts) {
            if (auto found = view_of(text, image)) {
                return found;
            }
        }
    }

    if (image == box_id_) {
        return box_.view();
    }

    if (image == strip_id_) {
        return strip_.view();
    }

    for (const Bar& bar : bars_) {
        if (image == bar.image) {
            return bar.surface->view();
        }
    }

    for (const auto& [id, pictures] : own_) {
        if (auto found = pictures->find(image)) {
            return found;
        }
    }

    for (const auto& [picture, popup] : popups_) {
        if (auto found = popup->find(image)) {
            return found;
        }
    }

    return std::nullopt;
}

}  // namespace wh::renderer::match_view

// SPDX-License-Identifier: GPL-3.0-or-later
// The MatchView tests' stand-ins: text pictures (the objects' and the
// projectiles' labels too) that size each text by its characters and number
// it by its kind, a 24 by 18 wind bar with arrow strips, a match with a
// manager and one team on the panel, and a settings block whose game speed
// is 1.0. The teams' strip and ready prompt are stand-ins too.
#pragma once

#include <wh/renderer/match_view/match_view.hh>

#include <array>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace wh::renderer::match_view::testing {

inline constexpr std::int32_t LINE_HEIGHT = 8;
inline constexpr std::uint32_t TIMER_IDS = 100;
inline constexpr std::uint32_t BOARD_IDS = 200;
inline constexpr std::uint32_t NAME_IDS = 300;
inline constexpr std::uint32_t BAR_IDS = 400;
inline constexpr std::uint32_t OBJECT_IDS = 500;
inline constexpr std::uint32_t SHOT_IDS = 600;
inline constexpr std::uint32_t WORM_IDS = 700;
inline constexpr std::uint32_t ICON_BOX_ID = 790;
inline constexpr std::uint32_t READY_ID = 800;
inline constexpr std::uint32_t TEAM_STRIP_ID = 810;
inline constexpr std::uint32_t POPUP_ID = 820;
inline constexpr std::int32_t STRIP_WIDTH = 40;
inline constexpr std::int32_t STRIP_ROWS = 13;

class FakeTimer final : public TurnTimerPictures {
public:
    std::expected<TextResult, TextImageError> render(TimerText which, const TextRequest& request) override {
        if (fail) {
            return std::unexpected(TextImageError::NO_FONT);
        }

        return TextResult{.image = renderer::ImageId{TIMER_IDS + static_cast<std::uint32_t>(which)},
                          .width = static_cast<std::int32_t>(request.text.size()) * 6,
                          .height = 10};
    }

    renderer::IndexedSurface& box() override { return box_; }

    [[nodiscard]] renderer::ImageId box_image() const override { return renderer::ImageId{TIMER_IDS + 99}; }

    bool fail = false;

private:
    renderer::IndexedSurface box_{8, 6};
};

class FakeBoard final : public BoardPictures {
public:
    std::expected<TextResult, TextImageError> render(LineText which, const TextRequest& request) override {
        texts.emplace_back(request.text);

        if (fail) {
            return std::unexpected(TextImageError::NO_FONT);
        }

        return TextResult{.image = renderer::ImageId{BOARD_IDS + static_cast<std::uint32_t>(which)},
                          .width = static_cast<std::int32_t>(request.text.size()) * 4,
                          .height = 10};
    }

    void restart(LineText which) override { restarts.push_back(which); }

    std::vector<std::string> texts;
    std::vector<LineText> restarts;
    bool fail = false;
};

class FakePanel final : public TeamPanelPictures {
public:
    FakePanel() {
        for (std::size_t team = 0; team < bars_.size(); ++team) {
            pixels_[team].assign(std::size_t{128} * (LINE_HEIGHT + 1), 0);
            bars_[team].emplace(128, LINE_HEIGHT + 1, 128, pixels_[team]);
        }
    }

    std::expected<TextResult, TextImageError> name(std::int32_t team, const TextRequest& request) override {
        names.emplace_back(request.text);

        if (fail) {
            return std::unexpected(TextImageError::NO_FONT);
        }

        return TextResult{.image = renderer::ImageId{NAME_IDS + static_cast<std::uint32_t>(team)},
                          .width = static_cast<std::int32_t>(request.text.size()) * 5,
                          .height = 9};
    }

    renderer::IndexedSurface& bar(std::int32_t team) override {
        return bars_.at(static_cast<std::size_t>(team - 1)).value();
    }

    [[nodiscard]] renderer::ImageId bar_image(std::int32_t team) const override {
        return renderer::ImageId{BAR_IDS + static_cast<std::uint32_t>(team)};
    }

    std::optional<renderer::ImageView> flames(std::int32_t /*which*/) override { return std::nullopt; }

    std::vector<std::string> names;
    bool fail = false;

private:
    std::array<std::vector<std::uint8_t>, 6> pixels_{};
    std::array<std::optional<renderer::IndexedSurface>, 6> bars_{};
};

class FakeObjects final : public ObjectPictures {
public:
    std::expected<TextResult, TextImageError> render(ObjectText which, const TextRequest& request) override {
        texts.emplace_back(request.text);

        if (fail) {
            return std::unexpected(TextImageError::NO_FONT);
        }

        return TextResult{.image = renderer::ImageId{OBJECT_IDS + static_cast<std::uint32_t>(which)},
                          .width = static_cast<std::int32_t>(request.text.size()) * 4,
                          .height = 8};
    }

    std::vector<std::string> texts;
    bool fail = false;
};

class FakeProjectiles final : public ProjectilePictures {
public:
    std::expected<TextResult, TextImageError> render(ProjectileText which, const TextRequest& request) override {
        texts.emplace_back(request.text);

        if (fail) {
            return std::unexpected(TextImageError::NO_FONT);
        }

        return TextResult{.image = renderer::ImageId{SHOT_IDS + static_cast<std::uint32_t>(which)},
                          .width = static_cast<std::int32_t>(request.text.size()) * 4,
                          .height = 8};
    }

    std::vector<std::string> texts;
    bool fail = false;
};

class FakeWorms final : public WormPictures {
public:
    std::expected<TextResult, TextImageError> render(WormText which, const TextRequest& request) override {
        texts.emplace_back(request.text);

        if (fail) {
            return std::unexpected(TextImageError::NO_FONT);
        }

        return TextResult{.image = renderer::ImageId{WORM_IDS + static_cast<std::uint32_t>(which)},
                          .width = static_cast<std::int32_t>(request.text.size()) * 4,
                          .height = 8};
    }

    renderer::IndexedSurface& icon_box() override { return box; }

    renderer::ImageId icon_box_image() override { return renderer::ImageId{ICON_BOX_ID}; }

    std::vector<std::string> texts;
    renderer::IndexedSurface box{30, 30};
    bool fail = false;
};

// Every object shares one fake of each; the forgotten objects are listed.
class FakeStore final : public ObjectPictureStore {
public:
    ObjectPictures& objects(sim::ObjectId /*id*/) override { return object_texts; }

    ProjectilePictures& projectiles(sim::ObjectId /*id*/) override { return shot_texts; }

    WormPictures& worms(sim::ObjectId /*id*/) override { return worm_texts; }

    void forget(sim::ObjectId id) override { forgotten.push_back(id); }

    FakeObjects object_texts;
    FakeProjectiles shot_texts;
    FakeWorms worm_texts;
    std::vector<sim::ObjectId> forgotten;
};

// The teams' strip and ready prompt.
class FakeTeams final : public TeamPictures {
public:
    std::expected<TextResult, TextImageError> render(const TextRequest& request) override {
        texts.emplace_back(request.text);

        if (fail) {
            return std::unexpected(TextImageError::NO_FONT);
        }

        return TextResult{.image = renderer::ImageId{READY_ID},
                          .width = static_cast<std::int32_t>(request.text.size()) * 4,
                          .height = 10};
    }

    renderer::IndexedSurface& strip() override { return surface; }

    [[nodiscard]] renderer::ImageId strip_image() const override { return renderer::ImageId{TEAM_STRIP_ID}; }

    std::vector<std::string> texts;
    renderer::IndexedSurface surface{match_view::STRIP_WIDTH, match_view::STRIP_HEIGHT};
    bool fail = false;
};

// The score popups' own texts: what each was asked to show, in which slot,
// its face, and the ones forgotten.
class FakePopups final : public PopupPictureStore {
public:
    class Picture final : public PopupPicture {
    public:
        std::expected<TextResult, TextImageError> render(const TextRequest& request) override {
            texts.emplace_back(request.text);
            slots.push_back(request.slot);

            if (fail) {
                return std::unexpected(TextImageError::NO_FONT);
            }

            return TextResult{.image = renderer::ImageId{POPUP_ID}, .width = 12, .height = 9};
        }

        std::vector<std::string> texts;
        std::vector<std::int32_t> slots;
        bool fail = false;
    };

    PopupPicture& popup(std::uint32_t picture, std::int32_t face) override {
        faces[picture] = face;
        return pictures[picture];
    }

    void forget_popup(std::uint32_t picture) override {
        forgotten.push_back(picture);
        pictures.erase(picture);
    }

    std::map<std::uint32_t, Picture> pictures;
    std::map<std::uint32_t, std::int32_t> faces;
    std::vector<std::uint32_t> forgotten;
};

class FakeTexts final : public BoardTexts {
public:
    std::string text(const sim::LineText& keys) override { return "line " + std::to_string(keys.id); }
};

// Every picture a frame draws into.
struct Pictures {
    FakeTimer timer;
    FakeBoard board;
    FakePanel panel;
    FakeStore store;
    FakePopups popups;
    FakeTeams teams;
    renderer::IndexedSurface bar{24, 18};
    std::vector<std::uint8_t> strip = std::vector<std::uint8_t>(std::size_t{STRIP_WIDTH} * STRIP_ROWS, 1);
    MatchPictures match{
        .timer = timer,
        .board = board,
        .panel = panel,
        .per_object = store,
        .popups = popups,
        .teams = teams,
        .wind_bar = bar,
        .left_arrows = {.width = STRIP_WIDTH, .height = STRIP_ROWS, .stride = STRIP_WIDTH, .pixels = strip},
        .right_arrows = {.width = STRIP_WIDTH, .height = STRIP_ROWS, .stride = STRIP_WIDTH, .pixels = strip},
        .name_line_height = LINE_HEIGHT};
};

// A match whose manager has one team on the panel, and its settings block.
struct MatchFixture {
    std::unique_ptr<sim::MatchState> match = std::make_unique<sim::MatchState>();
    std::unique_ptr<sim::SettingsBlock> settings = std::make_unique<sim::SettingsBlock>();
    FakeTexts texts;

    MatchFixture() {
        static_cast<void>(match->objects.add_root(sim::Manager{}));
        settings->frame_time_scale = 0x10000;  // the speed's text hides at 1.0
        match->data.teams.team_count = 1;
        match->data.teams.teams[0].name = {'R', 'e', 'd'};
        match->data.random.health_bar_shown[0] = 0x8000;
        match->transient.standings.alliances.count = 1;
        match->transient.standings.teams[0].count = 1;
        match->transient.standings.teams[0].entries[0] = 1;
    }
};

inline FrameInput input() {
    FrameInput frame;
    frame.look.view_width = 640;
    frame.look.view_height = 400;
    frame.look.last_view_height = 400;
    return frame;
}

inline bool nothing_refused(const FrameRefusals& refusals) {
    return !refusals.turn_timer && !refusals.board && !refusals.replay_clock && !refusals.team_panel &&
           !refusals.board_line && !refusals.landscape_view && !refusals.landscape && !refusals.wind_bar &&
           !refusals.objects && !refusals.projectiles && !refusals.wormhead_hud;
}

}  // namespace wh::renderer::match_view::testing

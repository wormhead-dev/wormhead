// SPDX-License-Identifier: GPL-3.0-or-later
// wh::renderer::match_view::MatchView over whole matches: matches WA.exe
// played for the parity cases, recorded inside WA.exe, play through wh-sim
// with the view told of each event, and after every step the view draws the
// frame on the step and halfway to the next, refusing nothing. Between them
// they shoot, drown, fall, die, walk slopes, chat, replay a turn and end in
// sudden death. The stand-in pictures size each text by its characters, so
// this checks that the view takes every state a real match reaches, not what
// WA.exe's frames show.
#include <wh/renderer/list/draw_list.hh>
#include <wh/renderer/match_view/match_view.hh>
#include <wh/sim/match.hh>
#include <wh/sim/match_observer.hh>
#include <wh/sim/recording/recording.hh>

#include <support/dataset_files.hh>
#include <support/datasets.hh>
#include <support/match_view_fakes.hh>

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <format>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <type_traits>
#include <variant>

using wh::renderer::match_view::BoardTexts;
using wh::renderer::match_view::FrameInput;
using wh::renderer::match_view::FrameRefusals;
using wh::renderer::match_view::MatchView;

namespace {

namespace sim = wh::sim;
namespace fakes = wh::renderer::match_view::testing;

// Halfway from one step to the next, 16.16.
constexpr std::int32_t HALF_A_STEP = 0x8000;
// Message DISPLAY_FRAME's speed: 1.0.
constexpr std::int32_t FULL_SPEED = 0x10000;
// More names than WA.exe's weapon table has kinds, each the same.
constexpr std::size_t WEAPON_KINDS = 80;
constexpr auto WEAPON_NAMES = [] {
    std::array<std::string_view, WEAPON_KINDS> all{};
    all.fill("Weapon");
    return all;
}();

// Tells the view of each event as the step makes it, as a frontend does.
class Told final : public sim::MatchObserver {
public:
    Told(MatchView& view, BoardTexts& texts) : view_(view), texts_(texts) {}

    void on_event(const sim::MatchEvent& event) noexcept override { view_.on_event(event, texts_); }

private:
    MatchView& view_;
    BoardTexts& texts_;
};

bool refused(const FrameRefusals& refusals) {
    return !fakes::nothing_refused(refusals) || refusals.worms || refusals.worm_icons || refusals.team_strip ||
           refusals.ready_prompt || refusals.popups;
}

// The camera on the first worm still in the match, else where it was.
void follow_a_worm(const sim::MatchState& match, FrameInput& input) {
    for (const auto& node : match.objects) {
        if (const auto* worm = std::get_if<sim::Worm>(&node.kind); worm != nullptr && !node.removed) {
            input.camera.x = worm->entity.block.x;
            input.camera.y = worm->entity.block.y;
            return;
        }
    }
}

// Plays a recorded match through wh-sim and draws two frames a step through
// the view: the first thing that went wrong, or nothing.
std::optional<std::string> draw(const sim::recording::Recording& match) {
    auto state = sim::recording::starting_state(match);
    if (!state.has_value()) {
        return "no starting state";
    }

    static_assert(std::is_trivially_copyable_v<sim::SettingsBlock>);
    const auto settings = std::make_unique<sim::SettingsBlock>();
    std::memcpy(settings.get(), match.scheme.data(), std::min(match.scheme.size(), sizeof(sim::SettingsBlock)));
    MatchView view({.settings = *settings, .panel_wanted = true, .weapon_names = WEAPON_NAMES, .ready_label = "Ready"});
    fakes::Pictures pictures;
    fakes::FakeTexts texts;
    Told told(view, texts);

    std::size_t drawn = 0;
    for (std::size_t index = 0; index < match.steps.size(); ++index) {
        const sim::recording::Step& recorded = match.steps[index];
        if (recorded.before) {
            state = sim::recording::state_of(match, *recorded.before);
            if (!state.has_value()) {
                return std::format("step {}: no state to take over", index + 1);
            }

            view.renumbered();
        }

        sim::before_recorded_step(*state);
        sim::step(*state, recorded.commands, recorded.input, &told);
        view.after_step(*state);
        view.presentation(*state);
        view.slide(*state, {.speed = FULL_SPEED});

        for (const std::int32_t part : {0, HALF_A_STEP}) {
            FrameInput input = fakes::input();
            input.drawn_part = part;
            input.look.between_steps = part;
            follow_a_worm(*state, input);
            wh::renderer::DrawList list;
            if (refused(view.frame(*state, input, pictures.match, list))) {
                return std::format("step {} of {} refused a part of its frame", index + 1, match.steps.size());
            }

            drawn += list.records().size();
        }
    }

    if (drawn <= match.steps.size()) {
        return std::format("{} records for {} steps", drawn, match.steps.size());
    }

    return std::nullopt;
}

// Plays the recorded match `name`, at the dataset's top, and draws it.
void draw_recorded_match(std::string_view name) {
    const auto match =
        sim::recording::decode(sim::testing::file_bytes(wh::testing::recordings() / std::format("{}.wasim", name)));
    REQUIRE(match.has_value());
    REQUIRE_FALSE(match.value().steps.empty());
    if (const auto failure = draw(match.value())) {
        FAIL(*failure);
    }
}

}  // namespace

// One test case per match, so the test runner draws them side by side.
TEST_CASE("the recorded match bazooka draws through the view", "[match-view][dataset]") {
    draw_recorded_match("bazooka");
}

TEST_CASE("the recorded match bazooka-hit draws through the view", "[match-view][dataset]") {
    draw_recorded_match("bazooka-hit");
}

TEST_CASE("the recorded match chat-line draws through the view", "[match-view][dataset]") {
    draw_recorded_match("chat-line");
}

TEST_CASE("the recorded match combined-keys draws through the view", "[match-view][dataset]") {
    draw_recorded_match("combined-keys");
}

TEST_CASE("the recorded match drown-moving draws through the view", "[match-view][dataset]") {
    draw_recorded_match("drown-moving");
}

TEST_CASE("the recorded match fall-and-grave draws through the view", "[match-view][dataset]") {
    draw_recorded_match("fall-and-grave");
}

TEST_CASE("the recorded match high-jump draws through the view", "[match-view][dataset]") {
    draw_recorded_match("high-jump");
}

TEST_CASE("the recorded match human-aim draws through the view", "[match-view][dataset]") {
    draw_recorded_match("human-aim");
}

TEST_CASE("the recorded match human-backflip draws through the view", "[match-view][dataset]") {
    draw_recorded_match("human-backflip");
}

TEST_CASE("the recorded match instant-replay draws through the view", "[match-view][dataset]") {
    draw_recorded_match("instant-replay");
}

TEST_CASE("the recorded match instant-replay-skip draws through the view", "[match-view][dataset]") {
    draw_recorded_match("instant-replay-skip");
}

TEST_CASE("the recorded match menu-sudden-death draws through the view", "[match-view][dataset]") {
    draw_recorded_match("menu-sudden-death");
}

TEST_CASE("the recorded match slope draws through the view", "[match-view][dataset]") { draw_recorded_match("slope"); }

TEST_CASE("the recorded match sudden-death draws through the view", "[match-view][dataset]") {
    draw_recorded_match("sudden-death");
}

TEST_CASE("the recorded match turn-change draws through the view", "[match-view][dataset]") {
    draw_recorded_match("turn-change");
}

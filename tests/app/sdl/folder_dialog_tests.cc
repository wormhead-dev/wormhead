// SPDX-License-Identifier: GPL-3.0-or-later
#include <files/folder_answers.hh>
#include <input/registered_events.hh>

#include <wh/sdl/files/folder_dialog.hh>
#include <wh/sdl/input/events.hh>
#include <wh/sdl/input/gamepads.hh>
#include <wh/sdl/window/video.hh>

#include <catch2/catch_test_macros.hpp>

#include <SDL3/SDL_events.h>

#include <array>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <thread>
#include <variant>

using wh::sdl::DialogCancelled;
using wh::sdl::DialogFailed;
using wh::sdl::folder_answer;
using wh::sdl::FolderAnswer;
using wh::sdl::FolderAnswers;
using wh::sdl::FolderChosen;
using wh::sdl::FolderDialog;
using wh::sdl::FolderDialogAnswered;
using wh::sdl::Gamepads;
using wh::sdl::poll_event;
using wh::sdl::Video;
using wh::sdl::wait_event;

TEST_CASE("a folder dialog's list of one path is that folder chosen", "[dialogs]") {
    const std::array<const char*, 2> chosen{"C:/Games/Worms Armageddon", nullptr};
    CHECK(folder_answer(chosen.data(), "") ==
          FolderAnswer{FolderChosen{.folder = std::filesystem::path(u8"C:/Games/Worms Armageddon")}});
}

TEST_CASE("a folder dialog's path is UTF-8, letters past ASCII included", "[dialogs]") {
    // Robaki and a Polish l with a stroke.
    const std::array<const char*, 2> chosen{"C:/Gry/Robaki \xC5\x82", nullptr};
    CHECK(folder_answer(chosen.data(), "") ==
          FolderAnswer{FolderChosen{.folder = std::filesystem::path(u8"C:/Gry/Robaki \u0142")}});
}

TEST_CASE("a folder dialog's list of more than one path gives the first", "[dialogs]") {
    const std::array<const char*, 3> chosen{"C:/first", "C:/second", nullptr};
    CHECK(folder_answer(chosen.data(), "") ==
          FolderAnswer{FolderChosen{.folder = std::filesystem::path(u8"C:/first")}});
}

TEST_CASE("a folder dialog's empty list is a cancel", "[dialogs]") {
    const std::array<const char*, 1> chosen{nullptr};
    CHECK(folder_answer(chosen.data(), "") == FolderAnswer{DialogCancelled{}});
}

TEST_CASE("a folder dialog's null list is its error", "[dialogs]") {
    CHECK(folder_answer(nullptr, "no dialogs here") == FolderAnswer{DialogFailed{.error = "no dialogs here"}});
}

TEST_CASE("a folder dialog not opened has no answer", "[dialogs]") {
    FolderDialog dialog;
    CHECK_FALSE(dialog.take_answer().has_value());
}

TEST_CASE("an answer given on SDL's thread is taken on the app's, once", "[dialogs]") {
    FolderAnswers answers;
    REQUIRE(answers.begin());
    CHECK_FALSE(answers.take().has_value());

    std::thread([&answers] {
        const std::array<const char*, 2> chosen{"C:/Games/WA", nullptr};
        answers.answer(chosen.data(), "");
    }).join();

    CHECK(answers.take() ==
          std::optional<FolderAnswer>{FolderChosen{.folder = std::filesystem::path(u8"C:/Games/WA")}});
    CHECK_FALSE(answers.take().has_value());
}

TEST_CASE("a dialog doesn't open while one is open, and opens again once it answered", "[dialogs]") {
    FolderAnswers answers;
    REQUIRE(answers.begin());
    CHECK_FALSE(answers.begin());

    answers.answer(nullptr, "no dialogs here");
    CHECK(answers.begin());
    // An answer left untaken goes as the next dialog opens.
    CHECK_FALSE(answers.take().has_value());
}

TEST_CASE("an answer wakes the app's thread with an event, which a wait returns", "[dialogs]") {
    const Video video;
    if (!video.held()) {
        SKIP("no video driver");
    }

    Gamepads gamepads;
    while (poll_event(gamepads).has_value()) {
    }

    FolderAnswers answers;
    REQUIRE(answers.begin());
    std::thread([&answers] { answers.answer(nullptr, "no dialogs here"); }).join();
    // Queued before the wait, so the test never sleeps.
    CHECK(std::holds_alternative<FolderDialogAnswered>(wait_event(gamepads).value()));
    CHECK(answers.take() == std::optional<FolderAnswer>{DialogFailed{.error = "no dialogs here"}});
    CHECK_FALSE(poll_event(gamepads).has_value());
}

TEST_CASE("the folder dialog's event type is registered once, and polls as its event", "[dialogs]") {
    const Video video;
    if (!video.held()) {
        SKIP("no video driver");
    }

    const std::uint32_t type = wh::sdl::folder_dialog_answered_type();
    REQUIRE(type != 0);
    CHECK(wh::sdl::folder_dialog_answered_type() == type);

    while (poll_event().has_value()) {
    }

    SDL_Event event{};
    event.type = type;
    REQUIRE(SDL_PushEvent(&event));
    CHECK(std::holds_alternative<FolderDialogAnswered>(poll_event().value()));
    CHECK_FALSE(poll_event().has_value());
}

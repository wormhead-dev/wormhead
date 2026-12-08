// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/sdl/files/folder_dialog.hh>

#include <files/folder_answers.hh>
#include <input/registered_events.hh>

#include <wh/sdl/messages.hh>
#include <wh/utils/utf8.hh>

#include <SDL3/SDL_dialog.h>
#include <SDL3/SDL_events.h>

#include <cstdint>
#include <filesystem>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <utility>

namespace wh::sdl {

namespace {

// SDL's callback, with `userdata` the answers the dialog handed it, which the
// callback then owns.
void SDLCALL answered(void* userdata, const char* const* chosen, int /*filter*/) {
    const std::unique_ptr<std::shared_ptr<FolderAnswers>> answers(
        static_cast<std::shared_ptr<FolderAnswers>*>(userdata));
    // SDL's error is the thread's own, so it's read here.
    (*answers)->answer(chosen, chosen == nullptr ? last_error() : std::string());
}

}  // namespace

FolderAnswer folder_answer(const char* const* chosen, const std::string& error) {
    if (chosen == nullptr) {
        return DialogFailed{.error = error};
    }

    if (*chosen == nullptr) {
        return DialogCancelled{};
    }

    return FolderChosen{.folder = utils::utf8_path(*chosen)};
}

bool FolderAnswers::begin() {
    const std::scoped_lock lock(mutex_);
    if (open_) {
        return false;
    }

    open_ = true;
    answer_.reset();
    return true;
}

void FolderAnswers::answer(const char* const* chosen, const std::string& error) {
    FolderAnswer answer = folder_answer(chosen, error);
    {
        const std::scoped_lock lock(mutex_);
        open_ = false;
        answer_ = std::move(answer);
    }

    // SDL's queue takes events from any thread.
    if (const std::uint32_t type = folder_dialog_answered_type(); type != 0) {
        SDL_Event answered{};
        answered.type = type;
        SDL_PushEvent(&answered);
    }
}

std::optional<FolderAnswer> FolderAnswers::take() {
    const std::scoped_lock lock(mutex_);
    return std::exchange(answer_, std::nullopt);
}

FolderDialog::FolderDialog() : answers_(std::make_shared<FolderAnswers>()) {}

void FolderDialog::open(const Window& window, const std::filesystem::path& start) {
    // SDL may answer before it returns, as when it can't open a dialog, so
    // nothing is locked while it's called.
    if (!answers_->begin()) {
        return;
    }

    // SDL copies the location before it returns.
    const std::string location = utils::utf8_text(start);
    auto held = std::make_unique<std::shared_ptr<FolderAnswers>>(answers_);
    SDL_ShowOpenFolderDialog(&answered, held.release(), window.get(), location.empty() ? nullptr : location.c_str(),
                             false);
}

std::optional<FolderAnswer> FolderDialog::take_answer() { return answers_->take(); }

}  // namespace wh::sdl

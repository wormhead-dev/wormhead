// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <wh/sdl/files/folder_dialog.hh>

#include <mutex>
#include <optional>
#include <string>

namespace wh::sdl {

// The answer in SDL's terms: `chosen` is SDL's list of UTF-8 paths, empty on
// a cancel and null on an error, which is then `error`. A list of more than
// one gives its first.
[[nodiscard]] FolderAnswer folder_answer(const char* const* chosen, const std::string& error);

// A folder dialog's answers, handed from the thread SDL answers on to the
// app's.
class FolderAnswers {
public:
    // Whether a dialog may open: not while one is open.
    [[nodiscard]] bool begin();
    // SDL's answer, as folder_answer reads it, from any thread. It closes the
    // dialog and pushes a FolderDialogAnswered to wake the app's thread.
    void answer(const char* const* chosen, const std::string& error);
    // How the dialog closed, once, after it closes.
    [[nodiscard]] std::optional<FolderAnswer> take();

private:
    std::mutex mutex_;
    bool open_ = false;
    std::optional<FolderAnswer> answer_;
};

}  // namespace wh::sdl

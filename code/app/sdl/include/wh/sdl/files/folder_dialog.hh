// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <wh/sdl/window/window.hh>

#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <variant>

namespace wh::sdl {

struct FolderChosen {
    std::filesystem::path folder;

    bool operator==(const FolderChosen&) const = default;
};

struct DialogCancelled {
    bool operator==(const DialogCancelled&) const = default;
};

struct DialogFailed {
    std::string error;

    bool operator==(const DialogFailed&) const = default;
};

// How a folder dialog closed: a folder chosen, the dialog cancelled, or SDL's
// error.
using FolderAnswer = std::variant<FolderChosen, DialogCancelled, DialogFailed>;

class FolderAnswers;

// The system's own dialog that asks for a folder. SDL answers on a thread of
// its own, so the answer waits here until the app's thread takes it, on the
// FolderDialogAnswered event it then polls.
class FolderDialog {
public:
    FolderDialog();

    // Opens over `window`, which it keeps the input from where the system can,
    // in `start` when it isn't empty. While the dialog is open, another
    // doesn't open.
    void open(const Window& window, const std::filesystem::path& start);
    // How the dialog closed, once, after it closes.
    [[nodiscard]] std::optional<FolderAnswer> take_answer();

private:
    // Shared with SDL's callback, which may come after the dialog is gone.
    std::shared_ptr<FolderAnswers> answers_;
};

}  // namespace wh::sdl

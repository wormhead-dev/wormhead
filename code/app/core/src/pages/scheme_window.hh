// SPDX-License-Identifier: GPL-3.0-or-later
// wh::app::SchemeWindow -- Match setup's window over its panels that saves
// the scheme as one of the player's files, or deletes the file it is.
#pragma once

#include <wh/game/schemes/user_schemes.hh>

#include <cstdint>
#include <optional>
#include <string>

namespace wh::app {

struct SchemeWindow {
    enum class Kind : std::uint8_t {
        SAVE,
        DELETE,
    };

    Kind kind = Kind::SAVE;
    // The name typed, in UTF-8.
    std::string name;
    // The name is saved already: SAVE again saves over it.
    bool asks_over = false;
    // Why the name typed can't be a scheme's, since SAVE was pressed.
    std::optional<game::SchemeNameError> refused;

    friend bool operator==(const SchemeWindow&, const SchemeWindow&) = default;
};

// What one of the window's controls, or SAVE AS or DELETE, asks for.
enum class SchemeWindowAsk : std::uint8_t {
    SAVE_AS,      // open the window to save
    DELETE,       // open the window to delete
    NAME,         // the name, as it is typed
    SAVE,         // SAVE, or Enter in the name's box
    DELETE_FILE,  // DELETE in the window
    CANCEL,
};

struct SchemeWindowAction {
    SchemeWindowAsk ask = SchemeWindowAsk::CANCEL;
    // The name in the box, for NAME and an Enter's SAVE.
    std::optional<std::string> typed;

    bool operator==(const SchemeWindowAction&) const = default;
};

}  // namespace wh::app

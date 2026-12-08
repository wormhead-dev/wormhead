// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <string>

namespace wh::rmlui {

// A text of a data model that an element's `focus-shows` set as it took the
// focus: "settings.about=ui-audio" sets the model "settings"'s `about` to
// "ui-audio".
struct ShownText {
    std::string model;
    std::string name;
    std::string text;

    friend bool operator==(const ShownText&, const ShownText&) = default;
};

}  // namespace wh::rmlui

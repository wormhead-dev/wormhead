// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <wh/rmlui/page_layer.hh>
#include <wh/rmlui/ui.hh>

#include <filesystem>
#include <string>

namespace wh::app {

// A page of its own shown while the app says so, with nothing in it to
// press: the Please wait box (pages/please-wait.rml) and the spinner of the
// modern way into a match (pages/loading-spinner.rml).
class ShownPage {
public:
    // The page `name` from `page_file`, on `layer`.
    ShownPage(std::string name, std::filesystem::path page_file, rmlui::PageLayer layer);

    // The page shown while `shown`, and taken away when not: called every
    // moment, it opens or closes the page only when that changes.
    void follow(rmlui::UI& ui, bool shown);

private:
    std::string name_;
    std::filesystem::path page_file_;
    rmlui::PageLayer layer_;
    bool shown_ = false;
};

}  // namespace wh::app

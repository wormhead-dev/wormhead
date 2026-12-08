// SPDX-License-Identifier: GPL-3.0-or-later
#include <overlays/shown_page.hh>

#include <wh/rmlui/page_layer.hh>

#include <spdlog/spdlog.h>

#include <filesystem>
#include <string>
#include <utility>

namespace wh::app {

ShownPage::ShownPage(std::string name, std::filesystem::path page_file, rmlui::PageLayer layer)
    : name_(std::move(name))
    , page_file_(std::move(page_file))
    , layer_(layer) {}

void ShownPage::follow(rmlui::UI& ui, bool shown) {
    if (shown == shown_) {
        return;
    }

    if (!shown) {
        ui.hide(name_);
        shown_ = false;
        return;
    }

    if (const auto opened = ui.show(name_, page_file_, layer_); !opened) {
        // Without it what is under it shows on as it was.
        spdlog::warn("the page {} doesn't show: {}", name_, opened.error());
        return;
    }

    shown_ = true;
}

}  // namespace wh::app

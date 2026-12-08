// SPDX-License-Identifier: GPL-3.0-or-later
#include <overlays/toast.hh>

#include <wh/rmlui/page_layer.hh>
#include <wh/rmlui/page_values.hh>

#include <spdlog/spdlog.h>

#include <string>
#include <utility>

namespace wh::app {

namespace {

constexpr std::string_view PAGE_NAME = "toast";

}  // namespace

std::expected<void, std::string> Toast::add_model(rmlui::UI& ui) {
    return ui.add_model(MODEL, {{"heading", std::string()}, {"name", std::string()}, {"reason", std::string()}});
}

Toast::Toast(std::filesystem::path page_file) : page_file_(std::move(page_file)) {}

void Toast::show(rmlui::UI& ui, const Words& words) {
    if (shown_ && words == words_) {
        return;
    }

    for (const auto& [name, text] :
         {std::pair{"heading", &words.heading}, std::pair{"name", &words.name}, std::pair{"reason", &words.reason}}) {
        if (const auto set = ui.set_value(MODEL, name, *text); !set) {
            spdlog::error("the toast can't say {}: {}", *text, set.error());
            return;
        }
    }

    // Shown again, the page starts its fade over.
    if (const auto opened = ui.show(PAGE_NAME, page_file_, rmlui::PageLayer::OVERLAY); !opened) {
        spdlog::error("the toast doesn't show: {}", opened.error());
        return;
    }

    words_ = words;
    shown_ = true;
    until_ms_.reset();
}

void Toast::follow(rmlui::UI& ui, std::uint64_t now_ms) {
    if (!shown_) {
        return;
    }

    if (!until_ms_) {
        until_ms_ = now_ms + SHOWN_MS;
    }

    if (now_ms >= *until_ms_) {
        ui.hide(PAGE_NAME);
        shown_ = false;
        until_ms_.reset();
    }
}

}  // namespace wh::app

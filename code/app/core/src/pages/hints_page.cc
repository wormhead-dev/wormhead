// SPDX-License-Identifier: GPL-3.0-or-later
#include <pages/hints_page.hh>

#include <variant>

namespace wh::app {

namespace {

std::optional<bool> came_from(const ui::KeyChanged& /*changed*/) { return false; }

std::optional<bool> came_from(const ui::ActionChanged& /*changed*/) { return true; }

std::optional<bool> came_from(const ui::TextTyped& /*typed*/) { return std::nullopt; }

std::optional<bool> came_from(const ui::PointerMoved& /*moved*/) { return std::nullopt; }

std::optional<bool> came_from(const ui::PointerButtonChanged& /*changed*/) { return false; }

std::optional<bool> came_from(const ui::PointerWheel& /*turned*/) { return false; }

std::optional<bool> came_from(const ui::PointerLeft& /*left*/) { return std::nullopt; }

}  // namespace

void show_hints(rmlui::UI& ui, bool pad) { ui.set_page_class(PAD_CLASS, pad); }

std::optional<bool> from_pad(const ui::Event& event) {
    return std::visit([](const auto& happened) { return came_from(happened); }, event);
}

std::optional<bool> from_pad(const sdl::GamepadConnected& connected) {
    if (!connected.connected) {
        return std::nullopt;
    }

    return true;
}

}  // namespace wh::app

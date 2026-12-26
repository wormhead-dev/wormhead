// SPDX-License-Identifier: GPL-3.0-or-later
#include <overlays/simultaneous_hud.hh>

#include <overlays/toast.hh>

#include <wh/protocol/session/round_messages.hh>
#include <wh/rmlui/page_layer.hh>
#include <wh/rmlui/page_values.hh>

#include <spdlog/spdlog.h>

#include <cstdint>
#include <format>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>

namespace wh::app {

namespace {

constexpr std::string_view PAGE_NAME = "simultaneous-hud";
constexpr std::uint64_t MS_PER_SECOND = 1000;

std::uint64_t ceil_seconds(std::uint64_t remaining_ms) {
    return (remaining_ms / MS_PER_SECOND) + (remaining_ms % MS_PER_SECOND != 0 ? std::uint64_t{1} : std::uint64_t{0});
}

std::string peer_label(const RoundFaultNotice& fault) {
    if (!fault.name.empty()) {
        return fault.name;
    }

    return std::format("Player {}", static_cast<unsigned>(fault.peer) + 1U);
}

std::string_view short_fault_reason(protocol::session::RoundPeerFault fault) {
    switch (fault) {
    case protocol::session::RoundPeerFault::DISCONNECTED:
        return "disconnected";
    case protocol::session::RoundPeerFault::REVEAL_TIMEOUT:
        return "timed out";
    case protocol::session::RoundPeerFault::HASH_MISMATCH:
        return "hash mismatch";
    case protocol::session::RoundPeerFault::INVALID_REVEAL:
        return "invalid input";
    }

    return "left the round";
}

std::string_view fault_sentence(protocol::session::RoundPeerFault fault) {
    switch (fault) {
    case protocol::session::RoundPeerFault::DISCONNECTED:
        return "Disconnected before the round finished.";
    case protocol::session::RoundPeerFault::REVEAL_TIMEOUT:
        return "Did not reveal round input in time.";
    case protocol::session::RoundPeerFault::HASH_MISMATCH:
        return "Sent round input that did not match the commit.";
    case protocol::session::RoundPeerFault::INVALID_REVEAL:
        return "Sent invalid round input data.";
    }

    return "Left the simultaneous round.";
}

}  // namespace

Toast::Words round_fault_toast(std::span<const RoundFaultNotice> faults) {
    if (faults.empty()) {
        return {};
    }

    if (faults.size() == 1) {
        return {.heading = "Player left the round",
                .name = peer_label(faults.front()),
                .reason = std::string(fault_sentence(faults.front().fault))};
    }

    std::string names;
    for (const RoundFaultNotice& fault : faults) {
        if (!names.empty()) {
            names += ", ";
        }

        names += std::format("{} ({})", peer_label(fault), short_fault_reason(fault.fault));
    }

    return {.heading = "Players left the round",
            .name = std::move(names),
            .reason = "Their remaining worms were surrendered."};
}

std::expected<void, std::string> SimultaneousHud::add_model(rmlui::UI& ui) {
    return ui.add_model(MODEL, {{"text", std::string()}, {"waiting", false}});
}

SimultaneousHud::SimultaneousHud(std::filesystem::path page_file) : page_file_(std::move(page_file)) {}

void SimultaneousHud::follow(rmlui::UI& ui, const SimultaneousHudState& state) {
    const bool show = state.waiting || state.remaining_ms.has_value();
    if (!show) {
        if (shown_) {
            ui.hide(PAGE_NAME);
            shown_ = false;
            text_.clear();
            waiting_ = false;
        }

        return;
    }

    const bool waiting = state.waiting;
    std::string next_text =
        waiting ? std::string(WAITING_TEXT) : std::format("Recording: {}s", ceil_seconds(*state.remaining_ms));
    if (!shown_ || next_text != text_) {
        if (const auto set = ui.set_value(MODEL, "text", next_text); !set) {
            spdlog::error("the simultaneous HUD can't show {}: {}", next_text, set.error());
            return;
        }

        text_ = std::move(next_text);
    }

    if (!shown_ || waiting != waiting_) {
        if (const auto set = ui.set_value(MODEL, "waiting", waiting); !set) {
            spdlog::error("the simultaneous HUD can't update its state: {}", set.error());
            return;
        }

        waiting_ = waiting;
    }

    if (!shown_) {
        if (const auto opened = ui.show(PAGE_NAME, page_file_, rmlui::PageLayer::OVERLAY); !opened) {
            spdlog::error("the simultaneous HUD doesn't show: {}", opened.error());
            return;
        }

        shown_ = true;
    }
}

}  // namespace wh::app

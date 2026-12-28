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

std::string hud_text(const SimultaneousHudState& state) {
    if (state.waiting) {
        return std::string(SimultaneousHud::WAITING_TEXT);
    }

    return state.remaining_ms
               ? std::format("{}: {}s", SimultaneousHud::RECORDING_TEXT, ceil_seconds(*state.remaining_ms))
               : std::string(SimultaneousHud::RECORDING_TEXT);
}

std::string peer_label(const RoundFaultNotice& fault) { return player_label(fault.peer, fault.name); }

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
    case protocol::session::RoundPeerFault::OTHER_VERSION:
        return "another version";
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
    case protocol::session::RoundPeerFault::OTHER_VERSION:
        return "Plays with another version of WORMHEAD.";
    }

    return "Left the simultaneous round.";
}

}  // namespace

std::string player_label(std::uint8_t peer, const std::string& name) {
    return name.empty() ? std::format("Player {}", static_cast<unsigned>(peer) + 1U) : name;
}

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

Toast::Words parted_toast(std::span<const std::string> names) {
    if (names.empty()) {
        return {};
    }

    std::string all;
    for (const std::string& name : names) {
        if (!all.empty()) {
            all += ", ";
        }

        all += name;
    }

    return {.heading = "Out of sync", .name = std::move(all), .reason = "Their match is no longer the same as yours."};
}

Toast::Words lost_turn_toast(const LostTurn& lost) {
    switch (lost.loss) {
    case TurnLoss::LEFT_OUT:
        return {.heading = "Your turn was left out",
                .name = {},
                .reason = "This machine stood still for too long, and the others went on without it."};
    case TurnLoss::CUT_SHORT:
        return {.heading = "Your turn was cut short",
                .name = {},
                .reason = std::format("There was too much of it to send. Only its first {} seconds count.",
                                      lost.seconds_sent)};
    case TurnLoss::MINIMISED:
        return {.heading = "Your turn ended early",
                .name = {},
                .reason = "The window was minimised for too long. What you had played until then counts."};
    case TurnLoss::TIME_OVER:
        return {.heading = "Your turn ended early",
                .name = {},
                .reason = "The round's time was up. What you had played until then counts."};
    case TurnLoss::NOT_SENT:
        break;
    }

    return {.heading = "Your turn was lost", .name = {}, .reason = "It could not be sent to the others."};
}

std::expected<void, std::string> SimultaneousHud::add_model(rmlui::UI& ui) {
    return ui.add_model(MODEL, {{"text", std::string()}, {"waiting", false}});
}

SimultaneousHud::SimultaneousHud(std::filesystem::path page_file) : page_file_(std::move(page_file)) {}

void SimultaneousHud::follow(rmlui::UI& ui, const SimultaneousHudState& state) {
    const bool show = state.waiting || state.recording || state.remaining_ms.has_value();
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
    std::string next_text = hud_text(state);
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

// SPDX-License-Identifier: GPL-3.0-or-later
// A hosted game's WormNAT2 control link: the words the proxy sends.
#include <wh/protocol/wormnat/control.hh>

#include <format>

namespace wh::protocol::wormnat {

namespace {

// The module's failure mark, never a port it advertises.
constexpr std::uint16_t NO_PORT = 0xFFFF;

}  // namespace

void Control::received(std::span<const std::uint8_t> bytes) {
    for (const std::uint8_t byte : bytes) {
        if (step_ == ControlStep::REFUSED) {
            return;
        }

        if (!low_) {
            low_ = byte;
            continue;
        }

        const auto word =
            static_cast<std::uint16_t>(static_cast<unsigned>(*low_) | (static_cast<unsigned>(byte) << 8U));
        low_.reset();

        if (step_ == ControlStep::WAITING) {
            if (word == 0 || word == NO_PORT) {
                step_ = ControlStep::REFUSED;
                continue;
            }

            game_port_ = word;
            step_ = ControlStep::OPEN;
            continue;
        }

        if (word != 0) {
            players_.push_back(word);
        }
    }
}

std::optional<std::uint16_t> Control::take_player() {
    if (players_.empty()) {
        return std::nullopt;
    }

    const std::uint16_t port = players_.front();
    players_.pop_front();
    return port;
}

std::string advertised_address(std::string_view proxy, std::uint16_t game_port) {
    return std::format("{}:{}", proxy, game_port);
}

}  // namespace wh::protocol::wormnat

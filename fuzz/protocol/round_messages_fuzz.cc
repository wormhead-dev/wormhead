// SPDX-License-Identifier: GPL-3.0-or-later
// libFuzzer target for wh::protocol::session round messages and payload codecs.
// Checks canonical round-trip encoding (encode(decode(x)) == x), strict bounds
// on chunked reveals, and clean rejection of malformed untrusted bytes.
#include <wh/protocol/session/round_messages.hh>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <exception>
#include <optional>
#include <span>
#include <variant>
#include <vector>

namespace session = wh::protocol::session;

namespace {

void require(bool condition) {
    if (!condition) {
        std::terminate();
    }
}

void check_message(std::span<const std::uint8_t> input) {
    const auto decoded = session::decode_round_message(input);
    if (!decoded) {
        return;
    }

    std::vector<std::uint8_t> reencoded;
    if (const auto* commit = std::get_if<session::CommitMessage>(&*decoded)) {
        reencoded = session::encode_commit(*commit);
    } else if (const auto* close = std::get_if<session::CloseListMessage>(&*decoded)) {
        const auto encoded = session::encode_close_list(*close);
        require(encoded.has_value());
        reencoded = *encoded;
    } else if (const auto* chunk = std::get_if<session::RevealChunkMessage>(&*decoded)) {
        const auto encoded = session::encode_reveal_chunk(*chunk);
        require(encoded.has_value());
        reencoded = *encoded;

        session::RevealReassembler reassembler(chunk->round);
        const auto pushed = reassembler.push(*chunk);
        if (pushed && *pushed) {
            require((*pushed)->payload.size() <= session::ROUND_MAX_PAYLOAD_SIZE);
        }
    } else if (const auto* left = std::get_if<session::PeerLeftMessage>(&*decoded)) {
        const auto encoded = session::encode_peer_left(*left);
        require(encoded.has_value());
        reencoded = *encoded;
    } else if (const auto* final_msg = std::get_if<session::RoundFinalMessage>(&*decoded)) {
        const auto encoded = session::encode_round_final(*final_msg);
        require(encoded.has_value());
        reencoded = *encoded;
    } else if (const auto* progress = std::get_if<session::ProgressMessage>(&*decoded)) {
        reencoded = session::encode_progress(*progress);
    } else if (const auto* closing = std::get_if<session::ClosingMessage>(&*decoded)) {
        reencoded = session::encode_closing(*closing);
    }

    require(reencoded.size() == input.size());
    require(std::equal(reencoded.begin(), reencoded.end(), input.begin()));
}

void check_payload(std::span<const std::uint8_t> input) {
    if (input.size() < 6) {
        return;
    }

    const std::uint32_t round = std::uint32_t{input[1]} | (std::uint32_t{input[2]} << 8) |
                                (std::uint32_t{input[3]} << 16) | (std::uint32_t{input[4]} << 24);
    session::RoundValidation rules;
    rules.expected_round = round;
    rules.sender_slot = 0;
    const auto decoded = session::decode_round_payload(input, rules);
    if (!decoded) {
        return;
    }

    const auto reencoded = session::encode_round_payload(*decoded, rules);
    require(reencoded.has_value());
    require(reencoded->size() == input.size());
    require(std::equal(reencoded->begin(), reencoded->end(), input.begin()));

    const session::RoundNonce nonce{};
    const auto chunks = session::chunk_round_reveal(round, nonce, *reencoded);
    require(chunks.has_value());
    session::RevealReassembler reassembler(round);
    std::optional<session::RevealEnvelope> assembled;
    for (const auto& bytes : *chunks) {
        require(bytes.size() <= session::FRAME_CAPACITY);
        const auto msg = session::decode_round_message(bytes);
        require(msg.has_value());
        const auto step = reassembler.push(std::get<session::RevealChunkMessage>(*msg));
        require(step.has_value());
        if (*step) {
            assembled = *step;
        }
    }

    if (!assembled) {
        std::terminate();
    }

    require(assembled->payload == *reencoded);
}

}  // namespace

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size);

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size) {
    const std::span<const std::uint8_t> input(data, size);
    if (input.empty()) {
        return 0;
    }

    const auto rest = input.subspan(1);
    if ((input[0] & 1U) == 0) {
        check_message(rest);
    } else if ((input[0] & 2U) == 0) {
        check_payload(rest);
    } else {
        if ((input[0] & 4U) == 0) {
            const auto envelope = session::decode_reveal_envelope(rest);
            if (envelope) {
                require(envelope->payload.size() <= session::ROUND_MAX_PAYLOAD_SIZE);
                const auto encoded = session::encode_reveal_envelope(envelope->nonce, envelope->payload);
                require(encoded.has_value());
                require(encoded->size() == rest.size());
                require(std::equal(encoded->begin(), encoded->end(), rest.begin()));
            }
        } else {
            // Feed a sequence of length-prefixed reveal chunks into one reassembler.
            session::RevealReassembler reassembler(0);
            bool started = false;
            std::size_t at = 0;
            while (at + 2 <= rest.size()) {
                const std::size_t requested = std::size_t{rest[at]} | (std::size_t{rest[at + 1]} << 8);
                at += 2;
                const std::size_t len = std::min(requested, rest.size() - at);
                const auto msg = session::decode_round_message(rest.subspan(at, len));
                at += len;
                if (!msg) {
                    continue;
                }

                if (const auto* chunk = std::get_if<session::RevealChunkMessage>(&*msg)) {
                    if (!started) {
                        reassembler.reset(chunk->round);
                        started = true;
                    }

                    const auto step = reassembler.push(*chunk);
                    if (step && *step) {
                        require((*step)->payload.size() <= session::ROUND_MAX_PAYLOAD_SIZE);
                    }
                }
            }
        }
    }

    return 0;
}

// SPDX-License-Identifier: GPL-3.0-or-later
// libFuzzer target for wh::protocol::session: what a host and a client do with
// any packets that reach them. The input's first byte picks the logic
// version; the rest is messages, each a length byte and that many bytes,
// delivered to the client from its host and to the host from its first
// client, with a service tick after each. Checks: no crash or sanitizer
// report, every inbound block an id and a dword-rounded payload, and every
// status one WA.exe has.
#include <wh/protocol/session/session.hh>

#include <support/session_links.hh>

#include <algorithm>
#include <array>
#include <cstdint>
#include <exception>
#include <span>

namespace session = wh::protocol::session;
using wh::protocol::test::Message;
using wh::protocol::test::ScriptedLink;

namespace {

// A broken invariant ends the run; libFuzzer reports it as a crash.
void require(bool condition) {
    if (!condition) {
        std::terminate();
    }
}

void check(const session::Session& machine) {
    for (std::size_t peer = 0; peer < machine.peers(); ++peer) {
        const auto status = machine.status(peer);
        require(status >= session::PeerStatus::GONE && status <= session::PeerStatus::PLAYING);
        const session::BlockQueue& queue = machine.inbound(peer);
        for (std::size_t index = 0; index < queue.count(); ++index) {
            const auto block = queue.block(index);
            require(block.size() >= 4 && block.size() % 4 == 0);
        }

        require(queue.used() < queue.capacity());
    }
}

constexpr std::array<std::int32_t, 4> VERSIONS{500, 120, 59, 2};

}  // namespace

// libFuzzer calls it; declared first for -Wmissing-prototypes.
extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size);

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size) {
    const std::span<const std::uint8_t> input(data, size);
    if (input.empty()) {
        return 0;
    }

    const std::int32_t version = VERSIONS[input[0] % VERSIONS.size()];
    ScriptedLink to_host;
    ScriptedLink first;
    ScriptedLink second;
    session::Session client(
        session::Setup::make(
            {.peers = 3, .local = 1, .logic_version = version, .peer_versions = {version, version, version}},
            {&to_host})
            .value());
    session::Session host(
        session::Setup::make(
            {.peers = 3, .local = 0, .logic_version = version, .peer_versions = {version, version, version}},
            {&first, &second})
            .value());
    client.attach_engine();
    host.attach_engine();

    std::size_t at = 1;
    while (at < input.size()) {
        const std::size_t length = std::min<std::size_t>(input[at], input.size() - at - 1);
        const auto message = input.subspan(at + 1, length);
        at += 1 + length;
        to_host.inbox.emplace_back(Message(message.begin(), message.end()));
        first.inbox.emplace_back(Message(message.begin(), message.end()));
        client.service();
        host.service();
        check(client);
        check(host);
        (void)client.barrier();
        (void)host.take_reports();
    }

    return 0;
}

// SPDX-License-Identifier: GPL-3.0-or-later
// libFuzzer target for wh::protocol::wormnet::page. The input is a page body.
// Checks: no crash or sanitizer report, every tag within WA.exe's 999 bytes
// and free of '<', '>', CR and LF, every game row within its limits with a
// non-zero id listed once, a CONNECT's host non-empty and its port non-zero.
#include <wh/protocol/wormnet/page.hh>

#include <algorithm>
#include <bit>
#include <cstdint>
#include <exception>
#include <span>
#include <string>

namespace page = wh::protocol::wormnet::page;

namespace {

// The input as text.
std::string text_of(std::span<const std::uint8_t> bytes) {
    std::string text(bytes.size(), '\0');
    std::ranges::transform(bytes, text.begin(), [](std::uint8_t byte) { return std::bit_cast<char>(byte); });
    return text;
}

// A broken invariant ends the run; libFuzzer reports it as a crash.
void require(bool condition) {
    if (!condition) {
        std::terminate();
    }
}

}  // namespace

// libFuzzer calls it; declared first for -Wmissing-prototypes.
extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size);

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size) {
    const std::string body = text_of(std::span(data, size));

    for (const auto& tag : page::tags(body)) {
        require(tag.size() <= page::MAX_TAG_SIZE);
        require(tag.find_first_of("<>\r\n") == std::string::npos);
    }

    if (const auto server = page::find_irc_server(body)) {
        require(!server->host.empty());
        require(server->port != 0);
    }

    const auto rows = page::game_rows(body);
    for (std::size_t index = 0; index < rows.size(); ++index) {
        const auto& row = rows[index];
        require(row.id != 0);
        require(row.name.size() <= page::MAX_NAME_SIZE);
        require(row.host.size() <= page::MAX_NAME_SIZE);
        require(row.address.size() <= page::MAX_ADDRESS_SIZE);
        require(row.address_port() != 0);
        require(std::ranges::count(rows, row.id, &page::GameRow::id) == 1);

        if (const auto country = row.country()) {
            require(country->size() == 2);
        }
    }

    // The whole input as one row's fields and as one number.
    if (const auto row = page::parse_game_row(body)) {
        require(row->id != 0);
    }

    static_cast<void>(page::parse_decimal(body));
    return 0;
}

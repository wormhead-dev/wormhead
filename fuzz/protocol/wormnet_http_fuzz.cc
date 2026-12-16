// SPDX-License-Identifier: GPL-3.0-or-later
// libFuzzer target for wh::protocol::wormnet::http. The input is an answer, and
// a game's name. Checks: no crash or sanitizer report, the body is a tail of
// the input, a status of at most three digits or 1000, every cookie stored
// once by name, a request built with the cookies ends with its blank line,
// the ids kept under 40 bytes, the encoded name at most three times as long
// without a byte a request line or a query value cannot carry, and country
// flags stay in [0, 49] with 49 whenever country_word is 0.
#include <wh/protocol/wormnet/http.hh>

#include <algorithm>
#include <bit>
#include <cstdint>
#include <exception>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace http = wh::protocol::wormnet::http;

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
    const std::span<const std::uint8_t> bytes(data, size);
    const std::string text = text_of(bytes);

    const http::Response response = http::parse_response(bytes);
    require(response.body.size() <= size);
    require(text.ends_with(response.body));
    require((response.status >= 0 && response.status <= 999) || response.status == 1000);

    std::vector<http::Cookie> jar;

    for (const http::Cookie& cookie : response.cookies) {
        http::store_cookie(jar, cookie);
    }

    for (const http::Cookie& cookie : jar) {
        require(std::ranges::count(jar, cookie.name, &http::Cookie::name) == 1);
    }

    const std::string request = http::request_text("h", http::DEFAULT_PORT, "x", http::Edition::STEAM, jar);
    require(request.starts_with("GET Http://h:80/wormageddonweb/x HTTP/1.0\r\n"));
    require(request.ends_with("\r\n\r\n"));

    require(http::kept_id(response.game_id.value_or(text)).size() < http::ID_CAPACITY);

    const std::string name = http::encode_game_name(text);
    require(name.size() <= 3 * size);
    require(std::ranges::none_of(name, [](char letter) {
        return std::bit_cast<std::uint8_t>(letter) <= ' ' || std::string_view("\"#&'+<>\\").contains(letter);
    }));
    const std::uint16_t country = http::country_word(text);
    const std::int32_t flag = http::country_flag_index(text);
    const std::int32_t unknown_flag = http::flag_index(http::UNKNOWN_FLAG);
    require(flag >= 0 && flag <= unknown_flag);
    require(country != 0 || flag == unknown_flag);

    http::CreateGame game;
    game.name = text;
    game.channel = text;
    game.loc = flag;
    game.country = country;
    const std::string path = http::create_game_path(game);
    require(path.starts_with("Game.asp?Cmd=Create&Name=" + name + "&HostIP="));
    return 0;
}

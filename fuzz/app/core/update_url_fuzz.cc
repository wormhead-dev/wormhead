// SPDX-License-Identifier: GPL-3.0-or-later
// The release check's URL parser and redirect resolver read bytes from the
// network. The first NUL splits a base address from a Location value; a
// resolved redirect must itself be a valid address, and an accepted one
// never carries user information or control bytes.
#include <update/update_url.hh>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <exception>
#include <optional>
#include <string>
#include <string_view>

namespace {

void require(bool condition) {
    if (!condition) {
        std::terminate();
    }
}

}  // namespace

// libFuzzer calls it; declared first for -Wmissing-prototypes.
extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size);

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size) {
    const std::string_view text(reinterpret_cast<const char*>(data), size);
    const std::size_t split = text.find('\0');
    const std::string_view base_text = text.substr(0, split);
    const std::string_view location = split == std::string_view::npos ? std::string_view() : text.substr(split + 1);

    const std::optional<wh::app::UpdateUrl> base = wh::app::parse_update_url(base_text);
    if (!base) {
        return 0;
    }
    const wh::app::UpdateUrl& base_url = base.value();
    require(base_url.scheme == "http" || base_url.scheme == "https");
    require(!base_url.host.empty());
    require(base_url.host.find('@') == std::string::npos);
    require(base_url.authority.find('@') == std::string::npos);
    require(base_url.port > 0);
    require(!base_url.path.empty() && base_url.path.front() == '/');
    require(std::ranges::none_of(base_text, [](char c) { return static_cast<unsigned char>(c) <= 0x20 || c == '#'; }));

    const std::optional<std::string> resolved = wh::app::resolve_update_location(base_url, location);
    if (!resolved) {
        return 0;
    }
    require(std::ranges::none_of(resolved.value(),
                                 [](char c) { return static_cast<unsigned char>(c) <= 0x20 || c == '#' || c == '@'; }));
    const std::optional<wh::app::UpdateUrl> target = wh::app::parse_update_url(resolved.value());
    require(target.has_value());
    const wh::app::UpdateUrl& target_url = target.value();
    require(target_url.scheme == "http" || target_url.scheme == "https");
    require(target_url.host.find('@') == std::string::npos);
    require(target_url.port > 0);
    require(!target_url.path.empty() && target_url.path.front() == '/');
    return 0;
}

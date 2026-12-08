// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/ui/sound.hh>

#include <algorithm>
#include <array>

namespace wh::ui {

namespace {

struct NamedSound {
    std::string_view name;
    Sound sound;
};

// A hover has no name: no page asks for one, the focus moving does.
constexpr auto NAMED_SOUNDS = std::to_array<NamedSound>({
    {.name = "click", .sound = Sound::CLICK},
    {.name = "refused", .sound = Sound::REFUSED},
    {.name = "yes", .sound = Sound::YES},
    {.name = "no", .sound = Sound::NO},
});

}  // namespace

std::optional<Sound> sound_named(std::string_view name) {
    const auto named = std::ranges::find(NAMED_SOUNDS, name, &NamedSound::name);
    if (named == NAMED_SOUNDS.end()) {
        return std::nullopt;
    }

    return named->sound;
}

}  // namespace wh::ui

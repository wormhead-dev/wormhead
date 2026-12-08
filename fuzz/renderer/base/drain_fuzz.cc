// SPDX-License-Identifier: GPL-3.0-or-later
// libFuzzer target for wh::renderer's draw list and drain. The input is a
// camera and a run of records, each a type byte and the words its fields
// take, pushed as a producer would. Invariants: the list never exceeds WA.exe's
// budget, a refused push changes nothing, and draining the same list twice
// gives the same calls (or the same fault), with no more calls than the
// records can make.
#include <wh/renderer/resolve/drain.hh>

#include <cstddef>
#include <cstdint>
#include <exception>
#include <span>
#include <vector>

namespace {

void require(bool condition) {
    if (!condition) {
        std::terminate();
    }
}

class Input {
public:
    explicit Input(std::span<const std::uint8_t> bytes) : bytes_(bytes) {}

    [[nodiscard]] bool empty() const { return bytes_.empty(); }

    std::uint8_t byte() {
        if (bytes_.empty()) {
            return 0;
        }

        const std::uint8_t value = bytes_.front();
        bytes_ = bytes_.subspan(1);
        return value;
    }

    std::uint32_t word() {
        std::uint32_t value = 0;

        for (int index = 0; index < 4; ++index) {
            value = (value << 8U) | byte();
        }

        return value;
    }

    std::int32_t signed_word() { return static_cast<std::int32_t>(word()); }

    wh::math::Fixed fixed() { return wh::math::Fixed::from_raw(signed_word()); }

    wh::renderer::SortKey key() { return wh::renderer::SortKey{signed_word()}; }

private:
    std::span<const std::uint8_t> bytes_;
};

std::vector<wh::renderer::PolylineVertex> vertices(Input& input) {
    std::vector<wh::renderer::PolylineVertex> result(input.byte() % 16U);
    for (wh::renderer::PolylineVertex& vertex : result) {
        vertex = {.x = input.fixed(), .y = input.fixed(), .depth = input.fixed()};
    }

    return result;
}

wh::renderer::Record record(Input& input) {
    using namespace wh::renderer;
    constexpr std::uint8_t KINDS = 11;

    switch (input.byte() % KINDS) {
    case 0:
        return FillArea{input.key(),   input.signed_word(), input.fixed(), input.fixed(),
                        input.fixed(), input.fixed(),       input.fixed()};
    case 1:
        return ScreenImage{input.key(),         input.fixed(),       input.fixed(),       ImageId{input.word()},
                           input.signed_word(), input.signed_word(), input.signed_word(), input.word()};
    case 2:
        return WorldImage{input.key(),         input.fixed(),       input.fixed(), ImageId{input.word()},
                          input.signed_word(), input.signed_word(), input.word()};
    case 3:
        return ScreenSprite{input.key(), input.fixed(), input.fixed(), input.word(), input.signed_word()};
    case 4:
        return WorldSprite{input.key(), input.fixed(), input.fixed(), input.word(), input.signed_word()};
    case 5:
        return LayerSprite{input.key(),   input.word(), input.fixed(),      input.fixed(),
                           input.fixed(), input.word(), input.signed_word()};
    case 6:
        return Polyline{input.signed_word(), vertices(input)};
    case 7:
        return TwoColourPolyline{input.signed_word(), input.signed_word(), vertices(input)};
    case 8:
        return OutlinedDot{input.key(), input.signed_word(), input.signed_word(), input.fixed(), input.fixed()};
    case 9:
        return TiledBackground{input.fixed(), ImageId{input.word()}, (input.byte() & 1U) != 0};
    default:
        return Landscape{input.fixed(), input.fixed(), input.signed_word()};
    }
}

// The most calls a record can make: one segment per vertex pair for the
// polylines, one call otherwise.
std::size_t most_calls(const wh::renderer::Record& record) {
    if (const auto* line = std::get_if<wh::renderer::Polyline>(&record)) {
        return line->vertices.empty() ? 0 : line->vertices.size() - 1;
    }

    if (const auto* line = std::get_if<wh::renderer::TwoColourPolyline>(&record)) {
        return line->vertices.empty() ? 0 : line->vertices.size() - 1;
    }

    return 1;
}

}  // namespace

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size);

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size) {
    Input input(std::span<const std::uint8_t>(data, size));
    const wh::renderer::Camera camera{input.fixed(), input.fixed(), input.fixed(), input.fixed()};
    wh::renderer::DrawList list;
    while (!input.empty()) {
        const std::size_t count = list.records().size();
        const std::int32_t free_bytes = list.free_bytes();

        if (!list.push(record(input))) {
            require(list.records().size() == count && list.free_bytes() == free_bytes);
        }

        require(list.records().size() <= wh::renderer::MAX_RECORDS && list.free_bytes() >= 0);
    }

    const auto first = wh::renderer::drain(list, camera);
    const auto second = wh::renderer::drain(list, camera);
    require(first == second);

    if (first) {
        std::size_t bound = 0;

        for (const wh::renderer::Record& queued : list.records()) {
            bound += most_calls(queued);
        }

        require(first->size() <= bound);
    }

    return 0;
}

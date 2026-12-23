// SPDX-License-Identifier: GPL-3.0-or-later
// The renderer's DXIL shaders link as each pipeline pairs them. D3D12 makes
// no pipeline whose pixel shader reads a value the vertex shader wrote in
// another register, and Vulkan does, so the containers' signatures are
// checked here on every platform.
#include <shader_code.hh>

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace shaders = wh::gpu::shaders;

namespace {

// A DXBC container: its parts' count at 28 and their offsets after it.
constexpr std::size_t PART_COUNT_AT = 28;
constexpr std::size_t PART_OFFSETS_AT = 32;
constexpr std::size_t WORD = 4;
// A part: its four letters and size, then its data.
constexpr std::size_t PART_HEADER = 8;
// A signature's data: its elements' count, then 32 bytes for each element
// from 8 on. Names lie at offsets from the data's start.
constexpr std::size_t ELEMENTS_AT = 8;
constexpr std::size_t ELEMENT_SIZE = 32;
constexpr std::size_t NAME_AT = 4;
constexpr std::size_t SEMANTIC_INDEX_AT = 8;
constexpr std::size_t COMPONENT_TYPE_AT = 16;
constexpr std::size_t REGISTER_AT = 20;
constexpr std::size_t MASK_AT = 24;

struct Element {
    std::string name;
    std::uint32_t semantic_index = 0;
    std::uint32_t component_type = 0;
    std::uint32_t register_index = 0;
    std::uint8_t mask = 0;
};

std::uint32_t word_at(std::span<const std::uint8_t> bytes, std::size_t at) {
    REQUIRE(at + WORD <= bytes.size());
    std::uint32_t word = 0;
    for (std::size_t byte = WORD; byte > 0; --byte) {
        word = (word << 8U) | bytes[at + byte - 1];
    }

    return word;
}

// The elements of the container's signature part named `part`, ISG1 or OSG1.
std::vector<Element> signature(std::span<const std::uint8_t> container, std::string_view part) {
    const std::uint32_t parts = word_at(container, PART_COUNT_AT);
    for (std::uint32_t index = 0; index < parts; ++index) {
        const std::size_t at = word_at(container, PART_OFFSETS_AT + (index * WORD));
        REQUIRE(at + PART_HEADER <= container.size());
        const std::string_view letters(reinterpret_cast<const char*>(&container[at]), WORD);
        if (letters != part) {
            continue;
        }

        const std::span<const std::uint8_t> data = container.subspan(at + PART_HEADER);
        std::vector<Element> elements;
        const std::uint32_t count = word_at(data, 0);
        for (std::uint32_t element = 0; element < count; ++element) {
            const std::size_t from = ELEMENTS_AT + (element * ELEMENT_SIZE);
            REQUIRE(from + ELEMENT_SIZE <= data.size());
            const std::size_t name_at = word_at(data, from + NAME_AT);
            REQUIRE(name_at < data.size());
            const auto* name = reinterpret_cast<const char*>(&data[name_at]);
            elements.push_back({.name = std::string(name, std::find(name, name + (data.size() - name_at), '\0')),
                                .semantic_index = word_at(data, from + SEMANTIC_INDEX_AT),
                                .component_type = word_at(data, from + COMPONENT_TYPE_AT),
                                .register_index = word_at(data, from + REGISTER_AT),
                                .mask = data[from + MASK_AT]});
        }

        return elements;
    }

    FAIL("the container has no " << part);
    return {};
}

}  // namespace

TEST_CASE("each pixel shader reads what its pipeline's vertex shader wrote, in the same registers", "[app]") {
    // The pairs gpu_renderer.cc's, presenter.cc's and lens.cc's pipelines make.
    const auto [vertex, pixel] = GENERATE(
        std::pair(&shaders::OP_QUAD_VS, &shaders::FILL_PS), std::pair(&shaders::PIXEL_VS, &shaders::PIXEL_PS),
        std::pair(&shaders::OP_QUAD_VS, &shaders::BLIT_PS), std::pair(&shaders::QUAD_VS, &shaders::PRESENT_PS),
        std::pair(&shaders::QUAD_VS, &shaders::RESOLVE_PS), std::pair(&shaders::QUAD_VS, &shaders::PRESENT_IMAGE_PS),
        std::pair(&shaders::QUAD_VS, &shaders::BLOOM_SOURCE_PS), std::pair(&shaders::QUAD_VS, &shaders::BLUR_PS),
        std::pair(&shaders::QUAD_VS, &shaders::BLOOM_PS), std::pair(&shaders::QUAD_VS, &shaders::LENS_PS),
        std::pair(&shaders::QUAD_VS, &shaders::RC_EMISSION_PS), std::pair(&shaders::QUAD_VS, &shaders::RC_SKY_PS),
        std::pair(&shaders::QUAD_VS, &shaders::RC_SEED_PS), std::pair(&shaders::QUAD_VS, &shaders::RC_FLOOD_PS),
        std::pair(&shaders::QUAD_VS, &shaders::RC_OCCUPANCY_PS), std::pair(&shaders::QUAD_VS, &shaders::RC_RAYS_PS),
        std::pair(&shaders::QUAD_VS, &shaders::RC_MERGE_PS), std::pair(&shaders::QUAD_VS, &shaders::RC_GATHER_PS),
        std::pair(&shaders::QUAD_VS, &shaders::RC_RESOLVE_PS));
    CAPTURE(vertex->entry, pixel->entry);
    const std::vector<Element> written = signature(vertex->dxil, "OSG1");
    const std::vector<Element> read = signature(pixel->dxil, "ISG1");
    REQUIRE_FALSE(read.empty());
    for (const Element& input : read) {
        CAPTURE(input.name, input.semantic_index, input.register_index);
        const auto output = std::ranges::find_if(written, [&input](const Element& element) {
            return element.name == input.name && element.semantic_index == input.semantic_index;
        });
        REQUIRE(output != written.end());
        CHECK(output->register_index == input.register_index);
        CHECK(output->component_type == input.component_type);
        CHECK((input.mask & ~output->mask) == 0);
    }
}

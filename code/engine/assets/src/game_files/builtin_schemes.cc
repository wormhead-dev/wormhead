// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/assets/game_files/builtin_schemes.hh>

#include <wh/assets/program/program_resource.hh>

#include <cstddef>
#include <cstdint>
#include <expected>
#include <span>
#include <string_view>

namespace wh::assets {

namespace {

constexpr std::string_view SCHEMES_TYPE = "SCHEMES";

}  // namespace

std::expected<BuiltinSchemes, BuiltinSchemesFailure> BuiltinSchemes::read(std::span<const std::uint8_t> program) {
    BuiltinSchemes schemes;
    for (const BuiltinScheme& builtin : builtin_schemes()) {
        const auto resource = program_resource(program, SCHEMES_TYPE, builtin.resource_id);
        if (!resource) {
            return std::unexpected(BuiltinSchemesFailure{
                .error = BuiltinSchemesError::PROGRAM, .program = resource.error(), .index = builtin.index});
        }

        if (!is_builtin_scheme_file(*resource)) {
            return std::unexpected(BuiltinSchemesFailure{.error = BuiltinSchemesError::NOT_SCHEME,
                                                         .program = ProgramError::NO_SUCH_RESOURCE,
                                                         .index = builtin.index});
        }

        schemes.files_.at(static_cast<std::size_t>(builtin.index - 1)).assign(resource->begin(), resource->end());
    }

    return schemes;
}

std::span<const std::uint8_t> BuiltinSchemes::file(std::int32_t index) const {
    return files_.at(static_cast<std::size_t>(builtin_scheme(index).index - 1));
}

SchemeBody BuiltinSchemes::load(std::int32_t index) const {
    return builtin_scheme_body(file(index), builtin_scheme(index).index);
}

}  // namespace wh::assets

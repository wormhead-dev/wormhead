// SPDX-License-Identifier: GPL-3.0-or-later
// libFuzzer target for wh::assets language files. A file that reads has
// every value inside its string buffer and NUL-terminated, the name at
// offset 1, and builds a table whose strings survive the consumers; the
// name-only read never returns more than it could have read.
#include <wh/assets/text/language.hh>

#include <array>
#include <cstdint>
#include <exception>
#include <span>
#include <string_view>

namespace assets = wh::assets;

namespace {

void require(bool condition) {
    if (!condition) {
        std::terminate();
    }
}

constexpr std::int32_t SAMPLE_VERSION = 0x23;
constexpr std::array<assets::LanguageString, 4> SAMPLED{assets::LanguageString::YES, assets::LanguageString::VOWELS,
                                                        assets::LanguageString::START_SOUND_LOAD_ERROR,
                                                        assets::LanguageString::GLIB_AUDIO_STREAM_ERROR};

}  // namespace

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size);

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size) {
    const std::span<const std::uint8_t> input(data, size);
    require(assets::read_language_name(input).size() < assets::LANGUAGE_NAME_READ_LIMIT);

    auto file = assets::read_language_file(input);
    if (!file) {
        require(file.error().line > 0 || file.error().error == assets::LanguageError::EMPTY_FILE);
        static_cast<void>(assets::language_error_text(file.error()));
        return 0;
    }

    require(file->name_offset == 1 && !file->strings.empty() && file->strings.front() == '\0');
    require(file->strings.back() == '\0');

    for (const assets::LanguageEntry& entry : file->entries) {
        require(entry.offset > file->name_offset && entry.offset < file->strings.size());
        require(file->strings[entry.offset - 1] == '\0');
    }

    const assets::LanguageTable table(std::move(*file));
    const auto grammar = assets::grammar_sets(&table, nullptr);
    const std::array<std::string_view, 2> arguments{"one", "two"};

    for (const assets::LanguageString id : SAMPLED) {
        const std::string_view value = assets::localized_string(id, &table, nullptr);
        const std::string processed = assets::apply_conditionals(value, SAMPLE_VERSION, true);
        require(processed.size() <= value.size() + value.size());
        static_cast<void>(assets::split_items(processed));
        static_cast<void>(assets::fill_arguments(processed, arguments, grammar));
    }

    return 0;
}

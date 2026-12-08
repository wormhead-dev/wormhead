// SPDX-License-Identifier: GPL-3.0-or-later
#include <files.hh>

#include <algorithm>
// NOLINTNEXTLINE(portability-restrict-system-includes): RmlUi seeks by C's SEEK_CUR and SEEK_END
#include <cstdio>
#include <filesystem>
#include <ios>
#include <string>
#include <utility>

namespace wh::rmlui {

namespace {

std::filesystem::path utf8_path(const Rml::String& path) {
    std::u8string units(path.size(), u8'\0');
    std::ranges::transform(path, units.begin(), [](char unit) { return static_cast<char8_t>(unit); });
    return {units};
}

std::ios::seekdir seek_from(int origin) {
    switch (origin) {
    case SEEK_CUR:
        return std::ios::cur;
    case SEEK_END:
        return std::ios::end;
    default:
        return std::ios::beg;
    }
}

}  // namespace

Rml::FileHandle Files::Open(const Rml::String& path) {
    std::ifstream stream(utf8_path(path), std::ios::binary);
    if (!stream.is_open()) {
        return 0;
    }

    const Rml::FileHandle file = next_++;
    open_.emplace(file, std::move(stream));
    return file;
}

void Files::Close(Rml::FileHandle file) { open_.erase(file); }

std::size_t Files::Read(void* buffer, std::size_t size, Rml::FileHandle file) {
    std::ifstream& stream = open_.at(file);
    stream.read(static_cast<char*>(buffer), static_cast<std::streamsize>(size));
    return static_cast<std::size_t>(stream.gcount());
}

bool Files::Seek(Rml::FileHandle file, long offset, int origin) {
    std::ifstream& stream = open_.at(file);
    // A read to the end leaves the stream failed until it's cleared.
    stream.clear();
    stream.seekg(offset, seek_from(origin));
    return !stream.fail();
}

std::size_t Files::Tell(Rml::FileHandle file) {
    std::ifstream& stream = open_.at(file);
    stream.clear();
    return static_cast<std::size_t>(stream.tellg());
}

}  // namespace wh::rmlui

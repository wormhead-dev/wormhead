// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/sdl/files/picture_file.hh>

#include <files/picture_header.hh>

#include <wh/sdl/messages.hh>

#include <SDL3/SDL_blendmode.h>
#include <SDL3/SDL_iostream.h>
#include <SDL3/SDL_pixels.h>
#include <SDL3/SDL_surface.h>

#include <SDL3_image/SDL_image.h>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <memory>
#include <new>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace wh::sdl {

namespace {

constexpr std::size_t RGB_BYTES = 3;

struct DestroySurface {
    void operator()(SDL_Surface* surface) const { SDL_DestroySurface(surface); }
};

using Surface = std::unique_ptr<SDL_Surface, DestroySurface>;

const char* type_name(PictureType type) {
    switch (type) {
    case PictureType::BMP:
        return "BMP";
    case PictureType::JPG:
        return "JPG";
    case PictureType::PCX:
        return "PCX";
    case PictureType::TGA:
        return "TGA";
    }
    return "";
}

}  // namespace

std::expected<PictureFile, std::string> read_picture_file(std::span<const std::uint8_t> bytes, PictureType type) {
    if (bytes.empty()) {
        return std::unexpected(std::string("the file is empty"));
    }
    // A small file may claim a huge picture: its header is read first. A file
    // whose size can't be read there is one SDL_image would refuse too, or an
    // icon its BMP reader would make room for before reading a pixel.
    const std::optional<std::uint64_t> pixels = header_pixels(bytes, type);
    if (!pixels) {
        return std::unexpected(std::string("the file isn't a BMP, JPG, PCX or TGA"));
    }
    if (*pixels > MOST_PICTURE_FILE_PIXELS) {
        return std::unexpected(std::string("the picture is too large"));
    }
    SDL_IOStream* stream = SDL_IOFromConstMem(bytes.data(), bytes.size());
    if (stream == nullptr) {
        return std::unexpected(last_error());
    }
    // The stream closes with the load.
    const Surface loaded(IMG_LoadTyped_IO(stream, true, type_name(type)));
    if (!loaded) {
        return std::unexpected(last_error());
    }
    const auto width = static_cast<std::uint32_t>(loaded->w);
    const auto height = static_cast<std::uint32_t>(loaded->h);

    // The picture is blitted straight into the bytes returned, its alpha
    // ignored.
    PictureFile picture{.width = width, .height = height, .rgb = {}};
    const std::size_t row_bytes = std::size_t{width} * RGB_BYTES;
    try {
        picture.rgb.resize(row_bytes * height);
    } catch (const std::bad_alloc&) {
        return std::unexpected(std::string("there is no memory for a picture this large"));
    }
    const Surface target(SDL_CreateSurfaceFrom(loaded->w, loaded->h, SDL_PIXELFORMAT_RGB24, picture.rgb.data(),
                                               static_cast<int>(row_bytes)));
    if (!target || !SDL_SetSurfaceBlendMode(loaded.get(), SDL_BLENDMODE_NONE) ||
        !SDL_BlitSurface(loaded.get(), nullptr, target.get(), nullptr)) {
        return std::unexpected(last_error());
    }
    return picture;
}

}  // namespace wh::sdl

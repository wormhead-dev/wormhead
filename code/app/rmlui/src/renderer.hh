// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <wh/rmlui/picture.hh>

#include <RmlUi/Core/Types.h>
#include <RmlUi_Renderer_SDL_GPU.h>

#include <SDL3/SDL_gpu.h>
#include <SDL3/SDL_video.h>

#include <functional>
#include <map>
#include <string>
#include <string_view>

namespace wh::rmlui {

// What a page names to show a picture the app made: "picture:" and its name.
// RmlUi joins an image's source to its page's folder before loading it, but
// leaves a source whose first ':' comes before any '/' or '\' as it is, taking
// it for a drive's, as in "C:/": the prefix's ':' comes first, so the source
// reaches LoadTexture whole, whatever the name holds.
inline constexpr std::string_view PICTURE_SOURCE = "picture:";

// RmlUi's SDL_GPU renderer, which also takes the pictures the app makes: an
// image whose source is PICTURE_SOURCE and a name draws the picture set by
// that name, and one never set draws a clear pixel. A texture the GPU can't
// make is marked failed by RmlUi for good: that source shows nothing again,
// whatever picture is set after.
class Renderer final : public RenderInterface_SDL_GPU {
public:
    Renderer(SDL_GPUDevice* gpu_device, SDL_Window* sdl_window, SDL_GPUSampleCount samples);

    Rml::TextureHandle LoadTexture(Rml::Vector2i& texture_dimensions, const Rml::String& source) override;

    // The picture by `name` from the next time its texture loads; its bytes
    // are width * height * 4.
    void set_picture(std::string_view name, Picture&& picture);

private:
    std::map<std::string, Picture, std::less<>> pictures_;
};

}  // namespace wh::rmlui

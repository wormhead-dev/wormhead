// SPDX-License-Identifier: GPL-3.0-or-later
#include <overlays/fallback_notices.hh>

#include <spdlog/spdlog.h>

namespace wh::app {

void FallbackNotices::drawn(const PictureFallbacks& fallbacks) {
    if (fallbacks.palette) {
        global_illumination_pending_ = false;
        if (!palette_shown_ && !palette_pending_) {
            spdlog::warn("using palette rendering for the GPU picture: {}", *fallbacks.palette);
            palette_pending_ = true;
        }

        return;
    }

    if (!fallbacks.global_illumination) {
        global_illumination_pending_ = false;
        return;
    }

    if (!global_illumination_logged_) {
        spdlog::warn("using ordinary lighting for global illumination: {}", *fallbacks.global_illumination);
        global_illumination_logged_ = true;
    }

    global_illumination_pending_ = !global_illumination_shown_;
}

std::optional<Toast::Words> FallbackNotices::due(bool toast_shown, const PictureFallbacks& fallbacks) {
    if (fallbacks.palette || !fallbacks.global_illumination) {
        global_illumination_pending_ = false;
    }

    if (toast_shown) {
        return std::nullopt;
    }

    if (palette_pending_) {
        palette_pending_ = false;
        palette_shown_ = true;
        return Toast::Words{.heading = "Switched to palette rendering",
                            .name = {},
                            .reason = "The GPU couldn't set up full-colour rendering. You can keep playing."};
    }

    if (global_illumination_pending_) {
        global_illumination_pending_ = false;
        global_illumination_shown_ = true;
        return Toast::Words{.heading = "Global illumination is off",
                            .name = {},
                            .reason =
                                "The GPU couldn't set up radiance cascades, so the match uses its ordinary lighting. "
                                "Your setting is kept for later."};
    }

    return std::nullopt;
}

}  // namespace wh::app

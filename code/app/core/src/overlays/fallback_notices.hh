// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <overlays/toast.hh>

#include <optional>
#include <string>

namespace wh::app {

// What a screen's GPU picture does in place of what was asked, each with its
// reason: palette rendering where full colour couldn't be set up, and
// ordinary lighting where global illumination couldn't. None where the
// picture is as asked.
struct PictureFallbacks {
    std::optional<std::string> palette;
    std::optional<std::string> global_illumination;
};

// The app's word to the player of a picture's fallbacks: each is logged once
// and told once, in a toast of its own after any notice already on the
// screen. Several screens may meet the same fallback, and the player hears
// of it from the first.
class FallbackNotices {
public:
    // A screen's picture was drawn with `fallbacks`. Palette rendering needs
    // neither global illumination nor ordinary lighting, so with it nothing
    // is said of them, and their one warning is kept for a picture in full
    // colour.
    void drawn(const PictureFallbacks& fallbacks);

    // The notice to show now, if one waits and no toast is shown.
    // `fallbacks` are those of the screen shown now: a notice of global
    // illumination that waits is the last screen's, and is dropped where
    // this one's works or draws with the palette.
    [[nodiscard]] std::optional<Toast::Words> due(bool toast_shown, const PictureFallbacks& fallbacks);

private:
    // Each notice waits for the toast to be free, and is shown once.
    bool palette_pending_ = false;
    bool palette_shown_ = false;
    bool global_illumination_pending_ = false;
    bool global_illumination_logged_ = false;
    bool global_illumination_shown_ = false;
};

}  // namespace wh::app

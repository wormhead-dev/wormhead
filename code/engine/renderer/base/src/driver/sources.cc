// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/renderer/driver/sources.hh>

namespace wh::renderer {

std::optional<ImageView> ImageSet::find(ImageId image) const {
    const auto found = images_.find(image);
    if (found == images_.end()) {
        return std::nullopt;
    }

    return found->second.view();
}

}  // namespace wh::renderer

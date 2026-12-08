// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/controls/actions/context_stack.hh>

#include <algorithm>
#include <iterator>

namespace wh::controls {

ContextStack ContextStack::everything() {
    ContextStack stack;

    for (std::size_t context = 0; context < CONTEXT_COUNT; ++context) {
        stack.push(static_cast<Context>(context));
    }

    return stack;
}

void ContextStack::push(Context context, Capture capture) {
    pop(context);
    layers_.push_back({.context = context, .capture = capture});
}

void ContextStack::pop(Context context) {
    std::erase_if(layers_, [context](const Layer& layer) { return layer.context == context; });
}

bool ContextStack::live(Context context, Control control, const BindingSet* bindings) const {
    const auto found =
        std::ranges::find_if(layers_, [context](const Layer& layer) { return layer.context == context; });
    if (found == layers_.end()) {
        return false;
    }

    return std::none_of(std::next(found), layers_.end(), [control, bindings](const Layer& layer) {
        return layer.capture == Capture::ALL || (layer.capture == Capture::KEYBOARD && control.is_key()) ||
               (layer.capture == Capture::BOUND && bindings != nullptr && bindings->binds(layer.context, control));
    });
}

bool ContextStack::contains(Context context) const {
    return std::ranges::any_of(layers_, [context](const Layer& layer) { return layer.context == context; });
}

}  // namespace wh::controls

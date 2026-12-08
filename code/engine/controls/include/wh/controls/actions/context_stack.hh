// SPDX-License-Identifier: GPL-3.0-or-later
// Which contexts are live, in priority order: the last pushed is on top. An
// action fires only while its context is live and no context above it
// captures its trigger's control.
#pragma once

#include <wh/controls/actions/binding_set.hh>
#include <wh/controls/actions/capture.hh>
#include <wh/controls/actions/context.hh>
#include <wh/controls/events/control.hh>

#include <cstddef>
#include <vector>

namespace wh::controls {

class ContextStack {
public:
    // Nothing live.
    ContextStack() = default;

    // Every context live and none capturing: WA.exe has no layers, so its
    // profile reads every action everywhere and lets its code decide.
    [[nodiscard]] static ContextStack everything();

    // The context on top, capturing as asked; a context already live moves
    // to the top with the new capture.
    void push(Context context, Capture capture = Capture::NONE);
    // The context off the stack, wherever it is.
    void pop(Context context);

    [[nodiscard]] bool contains(Context context) const;

    // A trigger on `control` may fire an action of `context`: a context above
    // it that captures BOUND takes the controls `bindings` give its own
    // actions (none without them).
    [[nodiscard]] bool live(Context context, Control control, const BindingSet* bindings = nullptr) const;

    friend bool operator==(const ContextStack&, const ContextStack&) = default;

private:
    struct Layer {
        Context context;
        Capture capture;

        friend bool operator==(const Layer&, const Layer&) = default;
    };

    std::vector<Layer> layers_;
};

}  // namespace wh::controls

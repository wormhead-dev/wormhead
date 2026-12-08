// SPDX-License-Identifier: GPL-3.0-or-later
// wh::rmlui::HintKeys -- F5, F6 and F7, and a gamepad's Y, X and Menu, press
// a page's foot hints on the way down to the focused element, so a field
// for text, which keeps the keys that reach it, doesn't keep the ones a hint
// marked `in-field` takes.
#pragma once

#include <page_events.hh>

#include <RmlUi/Core/Event.h>
#include <RmlUi/Core/EventListener.h>

namespace wh::rmlui {

// Listens to a page's key presses on the way down, ahead of the element
// they are for, and has `events` press the hint a key presses
// (PageEvents::press_hint). A key that pressed one goes no further.
class HintKeys final : public Rml::EventListener {
public:
    explicit HintKeys(PageEvents& events) : events_(&events) {}

    void ProcessEvent(Rml::Event& event) override;

private:
    PageEvents* events_;
};

}  // namespace wh::rmlui

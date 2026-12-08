// SPDX-License-Identifier: GPL-3.0-or-later
#include <hint_keys.hh>

#include <page_events.hh>

#include <RmlUi/Core/Event.h>
#include <RmlUi/Core/ID.h>
#include <RmlUi/Core/Input.h>

namespace wh::rmlui {

void HintKeys::ProcessEvent(Rml::Event& event) {
    if (event.GetId() != Rml::EventId::Keydown) {
        return;
    }

    const int key = event.GetParameter<int>("key_identifier", Rml::Input::KI_UNKNOWN);
    if (events_->press_hint(*event.GetTargetElement(), key)) {
        event.StopPropagation();
    }
}

}  // namespace wh::rmlui

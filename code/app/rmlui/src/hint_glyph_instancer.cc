// SPDX-License-Identifier: GPL-3.0-or-later
#include <hint_glyph_instancer.hh>

#include <RmlUi/Core/Element.h>
#include <RmlUi/Core/ElementText.h>
#include <RmlUi/Core/Factory.h>
#include <RmlUi/Core/Types.h>

#include <spdlog/spdlog.h>

#include <string>
#include <utility>

namespace wh::rmlui {

namespace {

void append_cap(Rml::Element& parent, const Rml::String& classes, const std::string& label) {
    Rml::XMLAttributes child_attributes;
    child_attributes.emplace("class", classes);
    Rml::ElementPtr cap = Rml::Factory::InstanceElement(&parent, "div", "div", child_attributes);
    if (!cap) {
        return;
    }

    Rml::ElementPtr text = Rml::Factory::InstanceElement(cap.get(), "#text", "#text", Rml::XMLAttributes());
    if (auto* node = dynamic_cast<Rml::ElementText*>(text.get()); node != nullptr) {
        node->SetText(label);
        cap->AppendChild(std::move(text));
    }

    parent.AppendChild(std::move(cap));
}

}  // namespace

Rml::ElementPtr HintGlyphInstancer::InstanceElement(Rml::Element* parent, const Rml::String& tag,
                                                    const Rml::XMLAttributes& attributes) {
    Rml::ElementPtr element = Rml::ElementInstancerGeneric<Rml::Element>::InstanceElement(parent, tag, attributes);
    // Element::Clone passes parent == nullptr and copies children itself.
    if (!element || parent == nullptr) {
        return element;
    }

    const auto found_key = attributes.find("key");
    if (found_key == attributes.end() || found_key->second.GetType() != Rml::Variant::STRING) {
        return element;
    }

    const Rml::String& key = found_key->second.GetReference<Rml::String>();
    if (key.empty()) {
        return element;
    }

    const auto found = glyphs_->find(key);
    if (found == glyphs_->end()) {
        spdlog::warn("a page names the hint-glyph {}, which is not registered", key);
        return element;
    }

    const HintGlyph& glyph = found->second;
    if (!glyph.both.empty()) {
        append_cap(*element, "glyph", glyph.both);
        return element;
    }

    if (!glyph.pad.empty()) {
        append_cap(*element, glyph.round ? "glyph round pad-only" : "glyph pad-only", glyph.pad);
    }

    if (!glyph.key.empty()) {
        append_cap(*element, "glyph key-only", glyph.key);
    }

    return element;
}

}  // namespace wh::rmlui

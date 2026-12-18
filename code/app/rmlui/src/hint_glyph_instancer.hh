// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

// Instantiates <hint-glyph key="..."> elements from registered HintGlyph caps.

#include <wh/rmlui/hint_glyph.hh>

#include <RmlUi/Core/Element.h>
#include <RmlUi/Core/ElementInstancer.h>
#include <RmlUi/Core/Types.h>

#include <functional>
#include <map>
#include <string>

namespace wh::rmlui {

// Creates a <hint-glyph> element containing the .glyph caps registered for
// its `key` attribute.
class HintGlyphInstancer final : public Rml::ElementInstancerGeneric<Rml::Element> {
public:
    using GlyphMap = std::map<std::string, HintGlyph, std::less<>>;

    explicit HintGlyphInstancer(const GlyphMap& glyphs) : glyphs_(&glyphs) {}

    Rml::ElementPtr InstanceElement(Rml::Element* parent, const Rml::String& tag,
                                    const Rml::XMLAttributes& attributes) override;

private:
    const GlyphMap* glyphs_;
};

}  // namespace wh::rmlui

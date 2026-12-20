// SPDX-License-Identifier: AGPL-3.0-or-later
// Blenda - Copyright (C) 2026 the Blenda authors (see AUTHORS).
// Free software under the GNU Affero General Public License v3 or later; see LICENSE.
//
// Blenda's look: dark workstation panels, one colour per layer, instrument pictures per category.
#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

namespace blenda::desktop::theme {

inline const juce::Colour bg { 0xff101216 };        // window
inline const juce::Colour panel { 0xff181b21 };     // panels
inline const juce::Colour panelHi { 0xff20242c };   // raised areas, rows
inline const juce::Colour line { 0xff2b313b };      // borders
inline const juce::Colour text { 0xffe7e9ee };
inline const juce::Colour textDim { 0xff8b93a3 };
inline const juce::Colour accent { 0xfff5a524 };    // Blenda amber

inline juce::Colour layerColour(int layer) {
    static const juce::Colour c[4] = { juce::Colour(0xfff5a524), juce::Colour(0xff2ec4b6), juce::Colour(0xff9b7bff), juce::Colour(0xffff6b6b) };
    return c[juce::jlimit(0, 3, layer)];
}

inline juce::Font font(float size, bool bold = false) {
    return juce::Font(juce::FontOptions(size, bold ? juce::Font::bold : juce::Font::plain));
}

inline void drawPanel(juce::Graphics& g, juce::Rectangle<float> r, juce::Colour fill = panel, float radius = 6.f) {
    g.setColour(fill);
    g.fillRoundedRectangle(r, radius);
    g.setColour(line);
    g.drawRoundedRectangle(r.reduced(0.5f), radius, 1.f);
}

inline void drawHeader(juce::Graphics& g, juce::Rectangle<int> r, const juce::String& title) {
    g.setColour(textDim);
    g.setFont(font(11.f, true));
    g.drawText(title.toUpperCase(), r, juce::Justification::centredLeft);
}

} // namespace blenda::desktop::theme

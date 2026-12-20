// SPDX-License-Identifier: AGPL-3.0-or-later
// Blenda - Copyright (C) 2026 the Blenda authors (see AUTHORS).
// Free software under the GNU Affero General Public License v3 or later; see LICENSE.
//
// Knobs, menus and toggles bound to Blenda's host parameters (rebindable: the same knob edits whichever
// layer is selected).
#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_gui_basics/juce_gui_basics.h>

#include "../BlendaParameter.h"
#include "Theme.h"

namespace blenda::desktop {

class BlendaLook final : public juce::LookAndFeel_V4 {
public:
    BlendaLook();
    void drawRotarySlider(juce::Graphics&, int x, int y, int w, int h, float pos, float start, float end, juce::Slider&) override;
    void drawLinearSlider(juce::Graphics&, int x, int y, int w, int h, float pos, float min, float max,
                          juce::Slider::SliderStyle, juce::Slider&) override;
    void drawButtonBackground(juce::Graphics&, juce::Button&, const juce::Colour&, bool over, bool down) override;
    void drawComboBox(juce::Graphics&, int w, int h, bool down, int bx, int by, int bw, int bh, juce::ComboBox&) override;
    juce::Font getComboBoxFont(juce::ComboBox&) override { return theme::font(12.f); }
    juce::Font getTextButtonFont(juce::TextButton&, int) override { return theme::font(11.f, true); }
    juce::Font getPopupMenuFont() override { return theme::font(13.f); }
};

// A labelled rotary knob: name above, value below. Double-click resets; drag with shift for fine control.
class Knob final : public juce::Component {
public:
    explicit Knob(const juce::String& name = {});
    void bind(BlendaParameter* p);   // nullptr: unbound (hidden value)
    void setName2(const juce::String& n) { name_ = n; repaint(); }
    void setColour2(juce::Colour c) { colour_ = c; slider_.setColour(juce::Slider::rotarySliderFillColourId, c); repaint(); }
    BlendaParameter* param() const noexcept { return param_; }
    void resized() override;
    void paint(juce::Graphics&) override;
    juce::Slider& slider() noexcept { return slider_; }

private:
    juce::Slider slider_;
    std::unique_ptr<juce::SliderParameterAttachment> att_;
    BlendaParameter* param_ = nullptr;
    juce::String name_;
    juce::Colour colour_ = theme::accent;
};

// A labelled menu for choice parameters.
class Choice final : public juce::Component {
public:
    explicit Choice(const juce::String& name = {});
    void bind(BlendaParameter* p);
    void resized() override;
    void paint(juce::Graphics&) override;
    juce::ComboBox& box() noexcept { return box_; }

private:
    juce::ComboBox box_;
    std::unique_ptr<juce::ComboBoxParameterAttachment> att_;
    juce::String name_;
};

// An on/off button for boolean parameters.
class Toggle final : public juce::TextButton {
public:
    explicit Toggle(const juce::String& label) : juce::TextButton(label) { setClickingTogglesState(true); }
    void bind(BlendaParameter* p);
    void setOnColour(juce::Colour c) { setColour(juce::TextButton::buttonOnColourId, c); }

private:
    std::unique_ptr<juce::ButtonParameterAttachment> att_;
};

// Lays out components in a grid of equal cells inside an area.
void layoutGrid(juce::Rectangle<int> area, int columns, int cellHeight, const std::vector<juce::Component*>& items, int gap = 4);

} // namespace blenda::desktop

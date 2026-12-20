// SPDX-License-Identifier: AGPL-3.0-or-later
// Blenda - Copyright (C) 2026 the Blenda authors (see AUTHORS).
// Free software under the GNU Affero General Public License v3 or later; see LICENSE.
#include "Controls.h"

namespace blenda::desktop {

BlendaLook::BlendaLook() {
    using namespace theme;
    setColour(juce::ResizableWindow::backgroundColourId, bg);
    setColour(juce::PopupMenu::backgroundColourId, panelHi);
    setColour(juce::PopupMenu::textColourId, text);
    setColour(juce::PopupMenu::highlightedBackgroundColourId, accent.withAlpha(0.85f));
    setColour(juce::PopupMenu::highlightedTextColourId, juce::Colours::black);
    setColour(juce::PopupMenu::headerTextColourId, textDim);
    setColour(juce::ComboBox::backgroundColourId, panelHi);
    setColour(juce::ComboBox::textColourId, text);
    setColour(juce::ComboBox::outlineColourId, line);
    setColour(juce::ComboBox::arrowColourId, textDim);
    setColour(juce::TextButton::buttonColourId, panelHi);
    setColour(juce::TextButton::buttonOnColourId, accent);
    setColour(juce::TextButton::textColourOffId, text);
    setColour(juce::TextButton::textColourOnId, juce::Colours::black);
    setColour(juce::Label::textColourId, text);
    setColour(juce::TextEditor::backgroundColourId, panelHi);
    setColour(juce::TextEditor::textColourId, text);
    setColour(juce::TextEditor::outlineColourId, line);
    setColour(juce::TextEditor::focusedOutlineColourId, accent);
    setColour(juce::ListBox::backgroundColourId, panel);
    setColour(juce::ScrollBar::thumbColourId, line.brighter(0.3f));
    setColour(juce::Slider::rotarySliderFillColourId, accent);
    setColour(juce::Slider::textBoxTextColourId, text);
    setColour(juce::AlertWindow::backgroundColourId, panel);
    setColour(juce::AlertWindow::textColourId, text);
}

void BlendaLook::drawRotarySlider(juce::Graphics& g, int x, int y, int w, int h, float pos, float start, float end, juce::Slider& s) {
    const auto r = juce::Rectangle<float>(float(x), float(y), float(w), float(h)).reduced(3.f);
    const float size = std::min(r.getWidth(), r.getHeight());
    const auto c = r.withSizeKeepingCentre(size, size);
    const float radius = size * 0.5f, cx = c.getCentreX(), cy = c.getCentreY();
    const float ang = start + pos * (end - start);
    const auto fill = s.findColour(juce::Slider::rotarySliderFillColourId);
    // track
    juce::Path track;
    track.addCentredArc(cx, cy, radius - 2.f, radius - 2.f, 0.f, start, end, true);
    g.setColour(theme::line.brighter(0.15f));
    g.strokePath(track, juce::PathStrokeType(3.f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    // value arc (from the centre for bipolar parameters)
    const bool bipolar = s.getMinimum() < 0.0 && s.getMaximum() > 0.0;
    const float from = bipolar ? start + float((0.0 - s.getMinimum()) / (s.getMaximum() - s.getMinimum())) * (end - start) : start;
    juce::Path arc;
    arc.addCentredArc(cx, cy, radius - 2.f, radius - 2.f, 0.f, std::min(from, ang), std::max(from, ang), true);
    g.setColour(s.isEnabled() ? fill : theme::textDim);
    g.strokePath(arc, juce::PathStrokeType(3.f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    // cap
    const float capR = radius * 0.66f;
    g.setGradientFill(juce::ColourGradient(theme::panelHi.brighter(0.25f), cx, cy - capR, theme::panel, cx, cy + capR, false));
    g.fillEllipse(cx - capR, cy - capR, capR * 2.f, capR * 2.f);
    g.setColour(theme::line);
    g.drawEllipse(cx - capR, cy - capR, capR * 2.f, capR * 2.f, 1.f);
    juce::Path ptr;
    ptr.addRoundedRectangle(-1.2f, -capR + 2.f, 2.4f, capR * 0.55f, 1.f);
    g.setColour(theme::text);
    g.fillPath(ptr, juce::AffineTransform::rotation(ang).translated(cx, cy));
}

void BlendaLook::drawLinearSlider(juce::Graphics& g, int x, int y, int w, int h, float pos, float, float,
                                  juce::Slider::SliderStyle style, juce::Slider& s) {
    if (style != juce::Slider::LinearVertical) { LookAndFeel_V4::drawLinearSlider(g, x, y, w, h, pos, 0, 0, style, s); return; }
    const float cx = float(x) + float(w) * 0.5f;
    g.setColour(theme::line.brighter(0.1f));
    g.fillRoundedRectangle(cx - 2.f, float(y), 4.f, float(h), 2.f);
    g.setColour(s.findColour(juce::Slider::rotarySliderFillColourId));
    g.fillRoundedRectangle(cx - 2.f, pos, 4.f, float(y + h) - pos, 2.f);
    g.setColour(theme::text);
    g.fillRoundedRectangle(cx - 11.f, pos - 4.f, 22.f, 8.f, 3.f);
}

void BlendaLook::drawButtonBackground(juce::Graphics& g, juce::Button& b, const juce::Colour&, bool over, bool down) {
    auto r = b.getLocalBounds().toFloat().reduced(0.5f);
    const bool on = b.getToggleState();
    juce::Colour fill = on ? b.findColour(juce::TextButton::buttonOnColourId) : b.findColour(juce::TextButton::buttonColourId);
    if (over) fill = fill.brighter(0.08f);
    if (down) fill = fill.darker(0.1f);
    g.setColour(fill);
    g.fillRoundedRectangle(r, 4.f);
    g.setColour(on ? fill.brighter(0.2f) : theme::line);
    g.drawRoundedRectangle(r, 4.f, 1.f);
}

void BlendaLook::drawComboBox(juce::Graphics& g, int w, int h, bool, int, int, int, int, juce::ComboBox& box) {
    auto r = juce::Rectangle<float>(0, 0, float(w), float(h)).reduced(0.5f);
    g.setColour(box.findColour(juce::ComboBox::backgroundColourId));
    g.fillRoundedRectangle(r, 4.f);
    g.setColour(theme::line);
    g.drawRoundedRectangle(r, 4.f, 1.f);
    juce::Path arrow;
    const float ax = float(w) - 12.f, ay = float(h) * 0.5f;
    arrow.addTriangle(ax - 4.f, ay - 2.f, ax + 4.f, ay - 2.f, ax, ay + 3.f);
    g.setColour(theme::textDim);
    g.fillPath(arrow);
}

// ---------------------------------------------------------------- Knob
Knob::Knob(const juce::String& name) : name_(name) {
    slider_.setSliderStyle(juce::Slider::RotaryHorizontalVerticalDrag);
    slider_.setTextBoxStyle(juce::Slider::NoTextBox, false, 0, 0);
    slider_.setRotaryParameters(juce::MathConstants<float>::pi * 1.25f, juce::MathConstants<float>::pi * 2.75f, true);
    slider_.setVelocityBasedMode(false);
    slider_.setMouseDragSensitivity(220);
    slider_.onValueChange = [this] { repaint(); };
    addAndMakeVisible(slider_);
}

void Knob::bind(BlendaParameter* p) {
    att_.reset();
    param_ = p;
    slider_.setEnabled(p != nullptr);
    if (p) {
        att_ = std::make_unique<juce::SliderParameterAttachment>(*p, slider_);
        slider_.setDoubleClickReturnValue(true, double(p->def().defaultValue));
        slider_.setTooltip(p->getName(64));
    }
    repaint();
}

void Knob::resized() {
    auto r = getLocalBounds();
    r.removeFromTop(13);
    r.removeFromBottom(13);
    slider_.setBounds(r);
}

void Knob::paint(juce::Graphics& g) {
    g.setColour(theme::textDim);
    g.setFont(theme::font(10.5f));
    g.drawText(name_, getLocalBounds().removeFromTop(13), juce::Justification::centred, true);
    if (param_) {
        g.setColour(theme::text);
        g.setFont(theme::font(10.5f));
        g.drawText(param_->getCurrentValueAsText(), getLocalBounds().removeFromBottom(13), juce::Justification::centred, true);
    }
}

// ---------------------------------------------------------------- Choice
Choice::Choice(const juce::String& name) : name_(name) { addAndMakeVisible(box_); }

void Choice::bind(BlendaParameter* p) {
    att_.reset();
    box_.clear(juce::dontSendNotification);
    if (!p) return;
    const auto items = p->getAllValueStrings();
    if (items.isEmpty()) {   // integer parameter: list its values
        const auto& d = p->def();
        for (int v = int(d.minValue); v <= int(d.maxValue); ++v) box_.addItem(juce::String(v), v - int(d.minValue) + 1);
    } else {
        box_.addItemList(items, 1);
    }
    att_ = std::make_unique<juce::ComboBoxParameterAttachment>(*p, box_);
}

void Choice::resized() {
    auto r = getLocalBounds();
    if (name_.isNotEmpty()) r.removeFromTop(14);
    box_.setBounds(r.withSizeKeepingCentre(r.getWidth(), std::min(r.getHeight(), 24)));
}

void Choice::paint(juce::Graphics& g) {
    if (name_.isEmpty()) return;
    g.setColour(theme::textDim);
    g.setFont(theme::font(10.5f));
    g.drawText(name_, getLocalBounds().removeFromTop(14), juce::Justification::centredLeft, true);
}

// ---------------------------------------------------------------- Toggle
void Toggle::bind(BlendaParameter* p) {
    att_.reset();
    if (p) att_ = std::make_unique<juce::ButtonParameterAttachment>(*p, *this);
}

void layoutGrid(juce::Rectangle<int> area, int columns, int cellHeight, const std::vector<juce::Component*>& items, int gap) {
    if (columns < 1) return;
    const int cw = (area.getWidth() - gap * (columns - 1)) / columns;
    for (size_t i = 0; i < items.size(); ++i) {
        const int c = int(i) % columns, r = int(i) / columns;
        if (items[i]) items[i]->setBounds(area.getX() + c * (cw + gap), area.getY() + r * (cellHeight + gap), cw, cellHeight);
    }
}

} // namespace blenda::desktop

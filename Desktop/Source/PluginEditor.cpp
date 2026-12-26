// SPDX-License-Identifier: AGPL-3.0-or-later
// Blenda - Copyright (C) 2026 the Blenda authors (see AUTHORS).
// Free software under the GNU Affero General Public License v3 or later; see LICENSE.
#include "PluginEditor.h"

namespace blenda::desktop {

namespace {
const char* const kPages[] = { "PLUGINS", "MIX", "BLEND", "SEQUENCE", "EFFECTS" };
constexpr int kNumPages = 5;
constexpr int kTopH = 62, kLeftW = 262, kRightW = 262, kMacroH = 92, kKeysH = 96, kTabH = 34;
} // namespace

BlendaEditor::BlendaEditor(BlendaProcessor& p)
    : AudioProcessorEditor(p), proc_(p), top_(p, state_), layers_(p, state_), layerSettings_(p, state_), browser_(p, state_),
      macros_(p), keyboard_(p), plugins_(p, state_), mix_(p, state_), blend_(p, state_), sequence_(p, state_), effects_(p, state_) {
    setLookAndFeel(&look_);
    addAndMakeVisible(root_);
    for (juce::Component* c : std::initializer_list<juce::Component*> { &top_, &layers_, &layerSettings_, &browser_, &macros_, &keyboard_ })
        root_.addAndMakeVisible(c);
    for (juce::Component* c : std::initializer_list<juce::Component*> { &plugins_, &mix_, &blend_, &sequence_, &effects_ }) root_.addChildComponent(c);
    state_.openPlugin = [this](int l) { windows_.open(l); };
    state_.closePlugin = [this](int l) { windows_.close(l); };
    proc_.pluginHost().beforeRemove = [this](int l) { windows_.close(l); };   // never a window on a closed plugin
    for (int i = 0; i < kNumPages; ++i) {
        auto* b = tabs_.add(new juce::TextButton(kPages[i]));
        b->setRadioGroupId(1);
        b->setClickingTogglesState(true);
        b->onClick = [this, i] { state_.selectPage(i); };
        root_.addAndMakeVisible(b);
    }
    state_.addChangeListener(this);
    proc_.onPresetChanged = [this] {
        juce::Component::SafePointer<BlendaEditor> safe(this);   // made outside the inner lambda (MSVC can't init-capture `this` there)
        juce::MessageManager::callAsync([safe] {
            if (!safe) return;
            safe->top_.refresh();
            safe->layers_.refresh();
            safe->browser_.refresh();
            safe->plugins_.rebuild();
            safe->repaint();
        });
    };
    showPage(0);
    setResizable(true, true);
    setResizeLimits(kWidth * 2 / 3, kHeight * 2 / 3, kWidth * 2, kHeight * 2);
    if (auto* c = getConstrainer()) c->setFixedAspectRatio(double(kWidth) / double(kHeight));
    setSize(kWidth, kHeight);
    startTimerHz(15);
}

BlendaEditor::~BlendaEditor() {
    proc_.onPresetChanged = nullptr;
    proc_.pluginHost().beforeRemove = nullptr;
    windows_.closeAll();
    state_.removeChangeListener(this);
    setLookAndFeel(nullptr);
}

void BlendaEditor::showPage(int p) {
    shownPage_ = p;
    juce::Component* pages[] = { &plugins_, &mix_, &blend_, &sequence_, &effects_ };
    for (int i = 0; i < kNumPages; ++i) {
        pages[i]->setVisible(i == p);
        tabs_[i]->setToggleState(i == p, juce::dontSendNotification);
    }
}

void BlendaEditor::changeListenerCallback(juce::ChangeBroadcaster*) {
    if (state_.page != shownPage_) showPage(state_.page);
    for (int i = 0; i < kNumPages; ++i) tabs_[i]->setColour(juce::TextButton::buttonOnColourId, theme::layerColour(state_.layer));
    repaint();
}

void BlendaEditor::timerCallback() {
    layers_.refresh();
    top_.refresh();
    keyboard_.repaint();
    macros_.repaint();
    switch (shownPage_) {
    case 2: blend_.refresh(); break;
    case 3: sequence_.refresh(); break;
    case 4: effects_.refresh(); break;
    default: break;
    }
}

void BlendaEditor::paint(juce::Graphics& g) { g.fillAll(theme::bg); }

void BlendaEditor::resized() {
    root_.setBounds(0, 0, kWidth, kHeight);
    root_.setTransform(juce::AffineTransform::scale(float(getWidth()) / float(kWidth), float(getHeight()) / float(kHeight)));
    auto r = juce::Rectangle<int>(0, 0, kWidth, kHeight);
    top_.setBounds(r.removeFromTop(kTopH));
    keyboard_.setBounds(r.removeFromBottom(kKeysH));
    macros_.setBounds(r.removeFromBottom(kMacroH));
    auto left = r.removeFromLeft(kLeftW);
    layers_.setBounds(left.removeFromTop(left.getHeight() * 54 / 100));
    layerSettings_.setBounds(left);
    browser_.setBounds(r.removeFromRight(kRightW));
    auto tabs = r.removeFromTop(kTabH).reduced(8, 4);
    const int tw = tabs.getWidth() / kNumPages;
    for (auto* t : tabs_) t->setBounds(tabs.removeFromLeft(tw).reduced(2, 0));
    for (juce::Component* c : std::initializer_list<juce::Component*> { &plugins_, &mix_, &blend_, &sequence_, &effects_ }) c->setBounds(r);
}

} // namespace blenda::desktop

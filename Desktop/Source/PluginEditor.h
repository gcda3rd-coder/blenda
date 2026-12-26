// SPDX-License-Identifier: AGPL-3.0-or-later
// Blenda - Copyright (C) 2026 the Blenda authors (see AUTHORS).
// Free software under the GNU Affero General Public License v3 or later; see LICENSE.
//
// The window: top bar; layers and layer settings on the left; page tabs (SOUNDS, INSTRUMENT, MIX, SEQUENCE,
// EFFECTS, PLUGINS) in the centre; the instrument browser on the right; eight sound controls and the keyboard below.
// Designed at 1200 x 800 and scaled as the window is resized.
#pragma once

#include "PluginProcessor.h"
#include "ui/HostUi.h"

namespace blenda::desktop {

class BlendaEditor final : public juce::AudioProcessorEditor, public juce::DragAndDropContainer, private juce::Timer,
                           private juce::ChangeListener {
public:
    static constexpr int kWidth = 1200, kHeight = 800;

    explicit BlendaEditor(BlendaProcessor&);
    ~BlendaEditor() override;
    void paint(juce::Graphics&) override;
    void resized() override;

    EditorState& state() noexcept { return state_; }   // for tests (switch pages, select layers)

private:
    void timerCallback() override;
    void changeListenerCallback(juce::ChangeBroadcaster*) override;
    void showPage(int p);

    BlendaProcessor& proc_;
    BlendaLook look_;
    EditorState state_;
    juce::Component root_;   // everything, laid out at the design size, scaled to the window
    TopBar top_;
    LayerList layers_;
    LayerSettings layerSettings_;
    PatchBrowser browser_;
    BlendBar macros_;
    KeyboardArea keyboard_;
    PluginBrowserPage plugins_;
    MixPage mix_;
    BlendPage blend_;
    SequencePage sequence_;
    EffectsPage effects_;
    PluginWindows windows_ { proc_ };
    juce::OwnedArray<juce::TextButton> tabs_;
    juce::TooltipWindow tooltips_ { this, 600 };
    int shownPage_ = -1;
};

} // namespace blenda::desktop

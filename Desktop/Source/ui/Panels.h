// SPDX-License-Identifier: AGPL-3.0-or-later
// Blenda - Copyright (C) 2026 the Blenda authors (see AUTHORS).
// Free software under the GNU Affero General Public License v3 or later; see LICENSE.
//
// The frame of the window: top bar, layer list and layer settings (left), instrument browser (right),
// macro knobs and keyboard (bottom).
#pragma once

#include "../PluginProcessor.h"
#include "Controls.h"

namespace blenda::desktop {

// What the interface is looking at (shared by every panel).
struct EditorState : juce::ChangeBroadcaster {
    int layer = 0;   // selected layer
    int page = 0;    // 0 sounds, 1 instrument, 2 mix, 3 sequence, 4 effects, 5 plugins
    void selectLayer(int l) { if (l != layer) { layer = l; sendChangeMessage(); } }
    void selectPage(int p) { if (p != page) { page = p; sendChangeMessage(); } }
};

juce::Image artImage(const juce::String& resourceName);   // cached instrument picture

class TopBar final : public juce::Component {
public:
    TopBar(BlendaProcessor&, EditorState&);
    void refresh();
    void resized() override;
    void paint(juce::Graphics&) override;
    void mouseUp(const juce::MouseEvent&) override;

private:
    void showPresetMenu();
    void stepPreset(int delta);
    void savePreset();
    BlendaProcessor& proc_;
    EditorState& st_;
    Knob master_ { "MAIN VOLUME" };
    juce::TextButton prev_ { "<" }, next_ { ">" }, save_ { "SAVE" }, init_ { "INIT" }, library_ { "LIBRARY" };
    juce::Rectangle<int> presetArea_, bpmArea_;
};

class LayerList final : public juce::Component, private juce::ChangeListener {
public:
    LayerList(BlendaProcessor&, EditorState&);
    ~LayerList() override { st_.removeChangeListener(this); }
    void refresh();
    void resized() override;
    void paint(juce::Graphics&) override;

private:
    struct Strip final : juce::Component {
        Strip(LayerList& o, int i);
        void paint(juce::Graphics&) override;
        void resized() override;
        void mouseUp(const juce::MouseEvent&) override;
        LayerList& owner;
        const int index;
        Toggle power { "" };
    };
    void changeListenerCallback(juce::ChangeBroadcaster*) override { repaint(); for (auto& s : strips_) s->repaint(); }
    BlendaProcessor& proc_;
    EditorState& st_;
    std::vector<std::unique_ptr<Strip>> strips_;
    friend struct Strip;
};

class LayerSettings final : public juce::Component, private juce::ChangeListener {
public:
    LayerSettings(BlendaProcessor&, EditorState&);
    ~LayerSettings() override { st_.removeChangeListener(this); }
    void resized() override;
    void paint(juce::Graphics&) override;

private:
    void changeListenerCallback(juce::ChangeBroadcaster*) override { rebind(); }
    void rebind();
    BlendaProcessor& proc_;
    EditorState& st_;
    Knob vol_ { "VOL" }, pan_ { "PAN" }, cutoff_ { "FILTER" }, send1_ { "FX1 REVERB" }, send2_ { "FX2 DELAY" };
    juce::TextButton seq_ { "SEQ" }, fx_ { "FX" };
};

class InstrumentBrowser final : public juce::Component, private juce::ListBoxModel {
public:
    InstrumentBrowser(BlendaProcessor&, EditorState&);
    void refresh();
    void resized() override;
    void paint(juce::Graphics&) override;

private:
    int getNumRows() override;
    void paintListBoxItem(int row, juce::Graphics&, int w, int h, bool selected) override;
    void listBoxItemClicked(int row, const juce::MouseEvent&) override;
    void listBoxItemDoubleClicked(int row, const juce::MouseEvent&) override;
    void rebuild();
    BlendaProcessor& proc_;
    EditorState& st_;
    juce::TextEditor search_;
    juce::ListBox list_ { "instruments", this };
    juce::TextButton load_ { "LOAD TO LAYER" };
    juce::String openCategory_;
    struct Row { bool header; juce::String category; int preset; };
    std::vector<Row> rows_;
};

class MacroBar final : public juce::Component {
public:
    explicit MacroBar(BlendaProcessor&);
    void refresh();
    void resized() override;
    void paint(juce::Graphics&) override;

private:
    BlendaProcessor& proc_;
    std::vector<std::unique_ptr<Knob>> knobs_;
};

class KeyboardArea final : public juce::Component {
public:
    explicit KeyboardArea(BlendaProcessor&);
    void resized() override;
    void paint(juce::Graphics&) override;

private:
    BlendaProcessor& proc_;
    juce::MidiKeyboardComponent keys_;
};

} // namespace blenda::desktop

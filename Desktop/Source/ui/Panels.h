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
    bool wholeSound = false;   // SOUNDS page: load a sound into the selected layer (default) or replace all layers
    bool preview = true;       // play a short preview when a sound is clicked or scrolled to
    int page = 0;    // 0 plugins, 1 mix, 2 blend, 3 sequence, 4 effects
    std::function<void(int)> openPlugin;   // a slot's plugin window
    std::function<void(int)> closePlugin;
    void selectLayer(int l) { if (l != layer) { layer = l; sendChangeMessage(); } }
    void selectPage(int p) { if (p != page) { page = p; sendChangeMessage(); } }
};

juce::Image artImage(const juce::String& resourceName);   // cached instrument picture

// Drag-and-drop of sounds onto layer slots: "blenda-sound:<library index>".
inline juce::var soundDragDescription(int libraryIndex) { return "blenda-sound:" + juce::String(libraryIndex); }
inline int soundFromDrag(const juce::var& d) {
    const auto s = d.toString();
    return s.startsWith("blenda-sound:") ? s.fromFirstOccurrenceOf(":", false, false).getIntValue() : -1;
}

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
    juce::TextButton prev_ { "<" }, next_ { ">" }, save_ { "SAVE" }, init_ { "NEW" }, library_ { "LIBRARY" };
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
    struct Strip final : juce::Component, juce::DragAndDropTarget {
        Strip(LayerList& o, int i);
        void paint(juce::Graphics&) override;
        void resized() override;
        void mouseUp(const juce::MouseEvent&) override;
        void mouseDoubleClick(const juce::MouseEvent&) override;
        bool isInterestedInDragSource(const SourceDetails& d) override { return d.description.toString().startsWith("blenda-plugin:"); }
        void itemDragEnter(const SourceDetails&) override { dropHover = true; repaint(); }
        void itemDragExit(const SourceDetails&) override { dropHover = false; repaint(); }
        void itemDropped(const SourceDetails& d) override;
        LayerList& owner;
        const int index;
        Toggle power { "" };
        bool dropHover = false;
    };
    void changeListenerCallback(juce::ChangeBroadcaster*) override { repaint(); for (auto& s : strips_) s->repaint(); }
    void slotMenu(int layer);
    std::unique_ptr<juce::FileChooser> chooser_;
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
    Knob vol_ { "VOL" }, pan_ { "PAN" }, cutoff_ { "TRANSPOSE" }, send1_ { "FX1 REVERB" }, send2_ { "FX2 DELAY" };
    juce::TextButton seq_ { "SEQ" }, fx_ { "FX" }, open_ { "OPEN PLUGIN" };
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
    void selectedRowsChanged(int lastRowSelected) override;
    juce::var getDragSourceDescription(const juce::SparseSet<int>& rows) override;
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

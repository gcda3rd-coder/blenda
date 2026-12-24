// SPDX-License-Identifier: AGPL-3.0-or-later
// Blenda - Copyright (C) 2026 the Blenda authors (see AUTHORS).
// Free software under the GNU Affero General Public License v3 or later; see LICENSE.
//
// The centre pages: SOUNDS (whole presets), INSTRUMENT (the selected layer's sound), MIX (the four layers and
// the shared reverb and delay), SEQUENCE (the layer's arpeggiator and steps), EFFECTS (the layer's EQ and FX).
#pragma once

#include "Panels.h"

namespace blenda::desktop {

class Page : public juce::Component, protected juce::ChangeListener {
public:
    Page(BlendaProcessor& p, EditorState& s) : proc_(p), st_(s) { st_.addChangeListener(this); }
    ~Page() override { st_.removeChangeListener(this); }
    virtual void refresh() {}   // ~15 times a second while visible

protected:
    void changeListenerCallback(juce::ChangeBroadcaster*) override { rebind(); resized(); repaint(); }
    virtual void rebind() {}
    BlendaProcessor& proc_;
    EditorState& st_;
};

class SoundsPage final : public Page, private juce::ListBoxModel {
public:
    SoundsPage(BlendaProcessor&, EditorState&);
    void resized() override;
    void paint(juce::Graphics&) override;
    void mouseUp(const juce::MouseEvent&) override;

private:
    int getNumRows() override { return presets_.size(); }
    void paintListBoxItem(int row, juce::Graphics&, int w, int h, bool selected) override;
    void listBoxItemClicked(int row, const juce::MouseEvent&) override;
    void selectedRowsChanged(int lastRowSelected) override;
    juce::var getDragSourceDescription(const juce::SparseSet<int>& rows) override;
    void rebind() override;
    void showCategory(const juce::String& c);
    juce::String category_ { "Pianos" };
    juce::ToggleButton whole_ { "Replace all layers" }, preview_ { "Preview on click" };
    juce::Label target_;
    bool suppressPreview_ = false;
    juce::Array<int> presets_;
    juce::ListBox list_ { "sounds", this };
    std::vector<juce::Rectangle<int>> tiles_;
};

class InstrumentPage final : public Page {
public:
    InstrumentPage(BlendaProcessor&, EditorState&);
    void refresh() override;
    void resized() override;
    void paint(juce::Graphics&) override;

private:
    void rebind() override;
    void rebuildSources();
    Knob* knob(params::LayerParam p, const juce::String& name);
    Choice* choice(params::LayerParam p, const juce::String& name);
    std::vector<std::pair<params::LayerParam, std::unique_ptr<Knob>>> knobs_;
    std::vector<std::pair<params::LayerParam, std::unique_ptr<Choice>>> choices_;
    Toggle sync_ { "SYNC" };
    Choice engine_ { "ENGINE" };
    juce::ComboBox source_;
    juce::TextButton tabSource_ { "SOURCE" }, tabFilter_ { "FILTER & AMP" }, tabMod_ { "MODULATION" };
    int sub_ = 0, lastEngine_ = -1, lastBankSize_ = -1;
    std::vector<juce::Component*> visibleNow_;
};

class MixPage final : public Page {
public:
    MixPage(BlendaProcessor&, EditorState&);
    void resized() override;
    void paint(juce::Graphics&) override;

private:
    struct Strip {
        juce::Slider fader;
        std::unique_ptr<juce::SliderParameterAttachment> att;
        Knob pan { "PAN" }, s1 { "REVERB" }, s2 { "DELAY" }, tr { "TRANSPOSE" }, lo { "KEY LO" }, hi { "KEY HI" }, vlo { "VEL LO" }, vhi { "VEL HI" };
        Choice ch { "MIDI" };
    };
    Strip strips_[params::kNumLayers];
    Knob revSize_ { "SIZE" }, revDamp_ { "DAMP" }, revPre_ { "PREDELAY" }, revLvl_ { "LEVEL" };
    Choice dlyDiv_ { "TIME" };
    Toggle dlySync_ { "SYNC" };
    Knob dlyMs_ { "MS" }, dlyFb_ { "FEEDBACK" }, dlyTone_ { "TONE" }, dlyLvl_ { "LEVEL" }, tempo_ { "TEMPO" };
};

class SequencePage final : public Page {
public:
    SequencePage(BlendaProcessor&, EditorState&);
    void refresh() override;
    void resized() override;
    void paint(juce::Graphics&) override;
    void mouseUp(const juce::MouseEvent&) override;

private:
    void rebind() override;
    Toggle on_ { "ARP ON" }, latch_ { "LATCH" };
    Choice mode_ { "MODE" }, rate_ { "RATE" };
    Knob oct_ { "OCTAVES" }, gate_ { "GATE" }, swing_ { "SWING" }, len_ { "STEPS" };
    juce::Rectangle<int> stepArea_;
    int lastStep_ = -2;
};

class EffectsPage final : public Page {
public:
    EffectsPage(BlendaProcessor&, EditorState&);
    void refresh() override;
    void resized() override;
    void paint(juce::Graphics&) override;

private:
    void rebind() override;
    Knob eqLow_ { "LOW" }, eqMid_ { "MID" }, eqFreq_ { "MID FREQ" }, eqHigh_ { "HIGH" };
    struct Slot { Choice type { "TYPE" }; Knob p1, p2, p3, mix { "MIX" }; int lastType = -1; };
    Slot slots_[3];
};

// PLUGINS: your own VST3 instruments as layer sources (scan, choose, open the plugin's window, remove).
class PluginsPage final : public Page, private juce::Timer {
public:
    PluginsPage(BlendaProcessor&, EditorState&);
    ~PluginsPage() override;
    void resized() override;
    void paint(juce::Graphics&) override;
    void refresh() override;

    void openWindow(int layer);    // the plugin's own interface
    void closeWindow(int layer);

private:
    void timerCallback() override;
    void choose(int layer);
    void rebuild();
    struct Row {
        juce::Label name;
        juce::TextButton pick { "Choose plugin..." }, open { "Open window" }, remove { "Use Blenda sound" };
    };
    std::array<Row, 4> rows_;
    juce::TextButton scan_ { "Scan for plugins" }, addFolder_ { "Add folder..." };
    juce::Label status_, folders_;
    std::array<std::unique_ptr<juce::DocumentWindow>, 4> windows_;
    std::unique_ptr<juce::FileChooser> chooser_;
};

} // namespace blenda::desktop

// SPDX-License-Identifier: AGPL-3.0-or-later
// Blenda - Copyright (C) 2026 the Blenda authors (see AUTHORS).
// Free software under the GNU Affero General Public License v3 or later; see LICENSE.
//
// Blenda as a host for your own instruments: the plugin browser (your scanned VST3 / AUv3 instruments as tiles),
// the plugins' own windows, the BLEND page and bar, and the patch list.
#pragma once

#include "Pages.h"

namespace blenda::desktop {

inline juce::var pluginDragDescription(const juce::PluginDescription& d) { return "blenda-plugin:" + PluginHost::idOf(d); }
const juce::PluginDescription* pluginFromDrag(BlendaProcessor&, const juce::var&, juce::PluginDescription& out);
bool loadIntoSlot(BlendaProcessor&, int layer, const juce::PluginDescription&);   // shows any error

// the plugins' own interfaces, one window per slot
class PluginWindows {
public:
    explicit PluginWindows(BlendaProcessor& p) : proc_(p) {}
    ~PluginWindows() { closeAll(); }
    void open(int layer);
    void close(int layer) { windows_[size_t(layer)].reset(); }
    void closeAll() { for (auto& w : windows_) w.reset(); }
private:
    BlendaProcessor& proc_;
    std::array<std::unique_ptr<juce::DocumentWindow>, 4> windows_;
};

// PLUGINS: every scanned instrument as a tile (favourites, recent, then by maker), with search and scanning
class PluginBrowserPage final : public Page, private juce::Timer {
public:
    PluginBrowserPage(BlendaProcessor&, EditorState&);
    ~PluginBrowserPage() override;
    void resized() override;
    void paint(juce::Graphics&) override;
    void rebuild();

private:
    struct Tiles final : juce::Component {
        explicit Tiles(PluginBrowserPage& o) : owner(o) {}
        void paint(juce::Graphics&) override;
        void mouseDown(const juce::MouseEvent&) override;
        void mouseDrag(const juce::MouseEvent&) override;
        void mouseUp(const juce::MouseEvent&) override;
        void mouseMove(const juce::MouseEvent&) override;
        void mouseExit(const juce::MouseEvent&) override { hover = -1; repaint(); }
        int tileAt(juce::Point<int>) const;
        PluginBrowserPage& owner;
        int hover = -1, pressed = -1;
        bool dragged = false;
    };
    struct Item { bool header; juce::String title; juce::PluginDescription d; juce::Rectangle<int> box; };
    void timerCallback() override;
    void layoutTiles();
    void tileMenu(int index);
    std::vector<Item> items_;
    juce::TextEditor search_;
    juce::ComboBox show_;
    juce::TextButton scan_ { "SCAN FOR PLUGINS" }, addFolder_ { "ADD FOLDER..." };
    juce::Label status_;
    juce::Viewport view_;
    Tiles tiles_ { *this };
    std::unique_ptr<juce::FileChooser> chooser_;
    friend struct Tiles;
};

// BLEND: a square to move around; the four slots sit at its corners and each gets its share of the mix
class BlendPage final : public Page {
public:
    BlendPage(BlendaProcessor&, EditorState&);
    void refresh() override { repaint(); }
    void resized() override;
    void paint(juce::Graphics&) override;
    void mouseDown(const juce::MouseEvent&) override;
    void mouseDrag(const juce::MouseEvent&) override;
private:
    void moveTo(juce::Point<float>);
    juce::Rectangle<float> square_;
    Toggle on_ { "BLEND ON" };
    Knob glide_ { "GLIDE" };
};

// the bar under the pages: blend on, X, Y, glide, and each slot's share right now
class BlendBar final : public juce::Component {
public:
    explicit BlendBar(BlendaProcessor&);
    void resized() override;
    void paint(juce::Graphics&) override;
private:
    BlendaProcessor& proc_;
    Toggle on_ { "BLEND" };
    Knob x_ { "BLEND X" }, y_ { "BLEND Y" }, glide_ { "GLIDE" };
};

// your patches: click to load; folders become groups
class PatchBrowser final : public juce::Component, private juce::ListBoxModel {
public:
    PatchBrowser(BlendaProcessor&, EditorState&);
    void refresh();
    void resized() override;
    void paint(juce::Graphics&) override;
private:
    int getNumRows() override { return (int) rows_.size(); }
    void paintListBoxItem(int row, juce::Graphics&, int w, int h, bool selected) override;
    void listBoxItemClicked(int row, const juce::MouseEvent&) override;
    void rebuild();
    BlendaProcessor& proc_;
    EditorState& st_;
    juce::TextEditor search_;
    juce::ListBox list_ { "patches", this };
    juce::TextButton save_ { "SAVE PATCH" }, newPatch_ { "NEW" };
    struct Row { bool header; juce::String text; juce::File file; };
    std::vector<Row> rows_;
};

void savePatchDialog(BlendaProcessor&, juce::Component* parent);

} // namespace blenda::desktop

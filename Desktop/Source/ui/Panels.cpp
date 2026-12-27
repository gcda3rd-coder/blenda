// SPDX-License-Identifier: AGPL-3.0-or-later
// Blenda - Copyright (C) 2026 the Blenda authors (see AUTHORS).
// Free software under the GNU Affero General Public License v3 or later; see LICENSE.
#include "Panels.h"
#include "HostUi.h"
#include <map>

#include "BinaryData.h"
#include "blenda/engine/Engines.h"

namespace blenda::desktop {

using namespace params;

juce::Image artImage(const juce::String& name) {
    int size = 0;
    const char* data = BlendaData::getNamedResource(name.toRawUTF8(), size);
    if (!data) return {};
    return juce::ImageCache::getFromMemory(data, size);
}

// ================================================================ TopBar
TopBar::TopBar(BlendaProcessor& p, EditorState& s) : proc_(p), st_(s) {
    master_.bind(p.globalParam(MasterVol));
    addAndMakeVisible(master_);
    for (auto* b : { &prev_, &next_, &save_, &init_, &library_ }) addAndMakeVisible(b);
    prev_.onClick = [this] { stepPreset(-1); };
    next_.onClick = [this] { stepPreset(1); };
    init_.onClick = [this] { proc_.newPatch(); };
    init_.setTooltip("A new patch: four empty slots");
    save_.onClick = [this] { savePreset(); };
    save_.setTooltip("Save this patch: all four slots with their plugins and settings");
    library_.setVisible(false);
}

void TopBar::refresh() { repaint(); }

void TopBar::resized() {
    auto r = getLocalBounds().reduced(10, 6);
    r.removeFromLeft(150);   // logo
    master_.setBounds(r.removeFromLeft(78));
    r.removeFromLeft(14);
    r.removeFromRight(4);
    bpmArea_ = r.removeFromRight(96);
    r.removeFromRight(10);
    auto pa = r.reduced(0, 4);
    prev_.setBounds(pa.removeFromLeft(30));
    next_.setBounds(pa.removeFromRight(30));
    init_.setBounds(pa.removeFromRight(52).reduced(4, 6));
    save_.setBounds(pa.removeFromRight(56).reduced(4, 6));
    presetArea_ = pa.reduced(4, 0);
}

void TopBar::paint(juce::Graphics& g) {
    g.fillAll(theme::panel);
    g.setColour(theme::line);
    g.drawHorizontalLine(getHeight() - 1, 0.f, float(getWidth()));
    // logo: four blended discs, one per layer colour, and the name
    auto logo = juce::Rectangle<float>(14.f, float(getHeight()) * 0.5f - 13.f, 26.f, 26.f);
    for (int l = 0; l < 4; ++l) {
        g.setColour(theme::layerColour(l).withAlpha(0.75f));
        g.fillEllipse(logo.translated(float(l % 2) * 9.f - 4.f, float(l / 2) * 9.f - 4.f).reduced(4.f));
    }
    g.setColour(theme::text);
    g.setFont(theme::font(24.f, true));
    g.drawText("BLENDA", 48, 0, 110, getHeight(), juce::Justification::centredLeft);
    // preset display
    theme::drawPanel(g, presetArea_.toFloat(), juce::Colour(0xff0c0e12));
    g.setColour(theme::accent);
    g.setFont(theme::font(10.5f, true));
    g.drawText((proc_.presetCategory().isEmpty() ? juce::String("PATCH") : proc_.presetCategory()).toUpperCase(),
               presetArea_.reduced(12, 4).removeFromTop(14), juce::Justification::centredLeft);
    g.setColour(theme::text);
    g.setFont(theme::font(19.f, true));
    g.drawText(proc_.presetName(), presetArea_.reduced(12, 4).withTrimmedTop(12), juce::Justification::centredLeft, true);
    g.setColour(theme::textDim);
    g.setFont(theme::font(10.f));
    g.drawText("click for your patches", presetArea_.reduced(12, 4).removeFromTop(14), juce::Justification::centredRight);
    // tempo
    theme::drawPanel(g, bpmArea_.toFloat().reduced(0, 4), juce::Colour(0xff0c0e12));
    g.setColour(theme::textDim);
    g.setFont(theme::font(10.f, true));
    g.drawText("BPM", bpmArea_.reduced(8, 6).removeFromTop(12), juce::Justification::centredLeft);
    g.setColour(theme::text);
    g.setFont(theme::font(18.f, true));
    g.drawText(juce::String(proc_.hostTempo(), 1), bpmArea_.reduced(8, 6).withTrimmedTop(10), juce::Justification::centredLeft);
}

void TopBar::mouseUp(const juce::MouseEvent& e) {
    if (presetArea_.contains(e.getPosition())) showPresetMenu();
}

void TopBar::showPresetMenu() {
    proc_.rescanPatches();
    juce::PopupMenu menu;
    const auto& list = proc_.patches();
    std::map<juce::String, juce::PopupMenu> groups;
    for (int i = 0; i < list.size(); ++i) {
        const auto g = list[i].getParentDirectory() == BlendaProcessor::patchFolder() ? juce::String() : list[i].getParentDirectory().getFileName();
        groups[g].addItem(i + 1, list[i].getFileNameWithoutExtension(), true, i == proc_.currentPreset());
    }
    for (auto& [g, sub] : groups) if (g.isEmpty()) menu = sub;
    for (auto& [g, sub] : groups) if (g.isNotEmpty()) menu.addSubMenu(g, sub);
    if (list.isEmpty()) menu.addItem(-1, "No patches yet: load plugins into the slots, then SAVE", false);
    menu.addSeparator();
    menu.addItem(1000, "New patch (empty slots)");
    menu.addItem(1001, "Save patch...");
    menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(this).withTargetScreenArea(localAreaToGlobal(presetArea_)),
                       [this](int r) {
                           if (r == 1000) proc_.newPatch();
                           else if (r == 1001) savePreset();
                           else if (r > 0 && r <= proc_.patches().size()) proc_.loadPatch(proc_.patches()[r - 1]);
                       });
}

void TopBar::stepPreset(int delta) {
    proc_.rescanPatches();
    const int n = proc_.patches().size();
    if (n == 0) return;
    const int cur = proc_.currentPreset();
    proc_.loadPatch(proc_.patches()[((cur < 0 ? (delta > 0 ? -1 : 0) : cur) + delta + n) % n]);
}

void TopBar::savePreset() { savePatchDialog(proc_, this); }

// ================================================================ LayerList
LayerList::Strip::Strip(LayerList& o, int i) : owner(o), index(i) {
    power.bind(o.proc_.layerParam(i, On));
    power.setOnColour(theme::layerColour(i));
    power.setTooltip("Layer on/off");
    addAndMakeVisible(power);
}

void LayerList::Strip::resized() { power.setBounds(getWidth() - 30, 10, 20, 20); }

void LayerList::Strip::paint(juce::Graphics& g) {
    auto& proc = owner.proc_;
    auto& host = proc.pluginHost();
    const bool sel = owner.st_.layer == index;
    auto* h = host.hosted(index);
    const bool own = h == nullptr && proc.slotHasSound(index);   // one of the app's own sounds
    const bool on = proc.synth().params().layer(index, On) > 0.5f && (h != nullptr || own);
    const auto col = theme::layerColour(index);
    auto r = getLocalBounds().toFloat().reduced(1.f);
    theme::drawPanel(g, r, sel ? theme::panelHi.brighter(0.05f) : theme::panelHi);
    if (sel) { g.setColour(col); g.drawRoundedRectangle(r, 6.f, 1.5f); }
    if (dropHover) {   // a plugin is being dragged over this slot
        g.setColour(col.withAlpha(0.25f));
        g.fillRoundedRectangle(r, 6.f);
        g.setColour(col);
        g.drawRoundedRectangle(r, 6.f, 2.5f);
    }
    g.setColour(on ? col : theme::textDim.withAlpha(0.4f));
    g.fillRoundedRectangle(r.getX() + 3.f, r.getY() + 6.f, 4.f, r.getHeight() - 12.f, 2.f);
    g.setColour(on ? theme::text : theme::textDim);
    g.setFont(theme::font(13.f, true));
    g.drawText(juce::String(index + 1), 12, 6, 16, 16, juce::Justification::centred);
    // the plugin's badge
    auto badge = juce::Rectangle<float>(14.f, 26.f, 44.f, 44.f);
    if (h) {
        const auto c = juce::Colour::fromHSV(float((uint32_t) h->description().manufacturerName.toLowerCase().hashCode() % 360) / 360.f, 0.55f, 0.85f, 1.f);
        g.setGradientFill(juce::ColourGradient(c.brighter(0.2f), badge.getX(), badge.getY(), c.darker(0.4f), badge.getRight(), badge.getBottom(), false));
        g.fillRoundedRectangle(badge, 9.f);
        g.setColour(juce::Colours::white.withAlpha(on ? 1.f : 0.5f));
        g.setFont(theme::font(20.f, true));
        g.drawText(h->description().name.substring(0, 1).toUpperCase(), badge, juce::Justification::centred);
    } else if (own) {
        g.setGradientFill(juce::ColourGradient(col.brighter(0.2f), badge.getX(), badge.getY(), col.darker(0.5f), badge.getRight(), badge.getBottom(), false));
        g.fillRoundedRectangle(badge, 9.f);
        g.setColour(juce::Colours::white.withAlpha(on ? 1.f : 0.5f));
        g.setFont(theme::font(20.f, true));
        g.drawText(proc.layerName(index).substring(0, 1).toUpperCase(), badge, juce::Justification::centred);
    } else {
        g.setColour(theme::line);
        g.drawRoundedRectangle(badge.reduced(1.f), 9.f, 1.5f);
        g.setColour(theme::textDim);
        g.setFont(theme::font(22.f));
        g.drawText("+", badge, juce::Justification::centred);
    }
    const juce::String name = h ? h->description().name : own ? proc.layerName(index) : host.missing(index).isNotEmpty() ? "Not installed: " + host.missing(index) : juce::String("Empty slot");
    g.setColour(on ? theme::text : theme::textDim);
    g.setFont(theme::font(13.5f, true));
    g.drawText(name, 70, 22, getWidth() - 80, 18, juce::Justification::centredLeft, true);
    g.setColour(theme::textDim);
    g.setFont(theme::font(11.f));
    juce::String sub = h ? h->description().manufacturerName + (on ? "" : "  (off)")
                     : own ? proc.layerCategory(index) + (on ? "" : "  (off)")
                           : juce::String("pick or drag in an instrument (right-click: sounds)");
    if (h && proc.synth().params().layer(index, ArpOn) > 0.5f) sub << "  |  SEQ";
    g.drawText(sub, 70, 40, getWidth() - 80, 16, juce::Justification::centredLeft, true);
    // its share of the blend
    const float w = float(getWidth() - 82);
    g.setColour(theme::line);
    g.fillRoundedRectangle(70.f, 62.f, w, 4.f, 2.f);
    const float share = (h || own) ? proc.blendShare(index) : 0.f;
    g.setColour(col.withAlpha(0.9f));
    g.fillRoundedRectangle(70.f, 62.f, w * share * share, 4.f, 2.f);
}

void LayerList::Strip::mouseUp(const juce::MouseEvent& e) {
    owner.st_.selectLayer(index);
    if (e.mods.isPopupMenu() || (e.source.isTouch() && e.getLengthOfMousePress() > 450)) owner.slotMenu(index);
}

void LayerList::Strip::mouseDoubleClick(const juce::MouseEvent&) {
    if (owner.proc_.pluginHost().hosted(index)) { if (owner.st_.openPlugin) owner.st_.openPlugin(index); }
    else if (owner.proc_.slotHasSound(index)) owner.slotMenu(index);
    else owner.st_.selectPage(0);   // empty: to the plugins
}

void LayerList::slotMenu(int l) {
    auto& host = proc_.pluginHost();
    auto* h = host.hosted(l);
    juce::PopupMenu m, recent;
    m.addSectionHeader("Slot " + juce::String(l + 1));
    m.addItem(1, "Open the plugin's window", h != nullptr && h->plugin().hasEditor());
    m.addItem(2, "Choose a plugin...");
    const auto rec = host.recentInstruments();
    for (int i = 0; i < rec.size(); ++i) recent.addItem(100 + i, rec[i].name + "  (" + rec[i].manufacturerName + ")");
    m.addSubMenu("Recently used", recent, rec.size() > 0);
    // the host app's own instruments (Roomtone's sounds), played by Blenda in this slot
    const auto sounds = proc_.packSounds();
    std::map<juce::String, std::map<juce::String, juce::PopupMenu>> packs;
    for (size_t i = 0; i < sounds.size(); ++i) packs[sounds[i].pack][sounds[i].category].addItem(1000 + int(i), sounds[i].name);
    for (auto& [pack, cats] : packs) {
        juce::PopupMenu pm;
        for (auto& [c, sub] : cats) pm.addSubMenu(c, sub);
        m.addSubMenu(pack, pm);
    }
    m.addSeparator();
    m.addItem(3, "Save slot preset...", h != nullptr);
    m.addItem(4, "Load slot preset...");
    m.addSeparator();
    m.addItem(5, "Clear slot", h != nullptr || host.missing(l).isNotEmpty() || proc_.slotHasSound(l));
    m.showMenuAsync({}, [this, l, rec, sounds](int r) {
        if (r >= 1000 && r - 1000 < int(sounds.size())) {
            if (st_.closePlugin) st_.closePlugin(l);
            proc_.loadSoundIntoSlot(l, sounds[size_t(r - 1000)].file);
        }
        auto& hst = proc_.pluginHost();
        if (r == 1 && st_.openPlugin) st_.openPlugin(l);
        if (r == 2) st_.selectPage(0);
        if (r >= 100 && r - 100 < rec.size()) loadIntoSlot(proc_, l, rec[r - 100]);
        if (r == 3) {
            auto* w = new juce::AlertWindow("Save slot preset", "Slot " + juce::String(l + 1) + ": its plugin, the plugin's settings and the slot's mix, "
                                            "effects and sequencer. Kept in Documents/Blenda/Slot Presets.", juce::MessageBoxIconType::NoIcon, this);
            w->addTextEditor("name", proc_.layerName(l), "Name");
            w->addButton("Save", 1, juce::KeyPress(juce::KeyPress::returnKey));
            w->addButton("Cancel", 0, juce::KeyPress(juce::KeyPress::escapeKey));
            w->enterModalState(true, juce::ModalCallbackFunction::create([this, w, l](int res) {
                if (res == 1 && w->getTextEditorContents("name").trim().isNotEmpty()) proc_.saveSlot(l, w->getTextEditorContents("name"));
            }), true);
        }
        if (r == 4) {
            chooser_ = std::make_unique<juce::FileChooser>("Load a slot preset", BlendaProcessor::slotFolder(), "*.blendaslot");
            chooser_->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                                  [this, l](const juce::FileChooser& fc) {
                                      if (fc.getResult().existsAsFile()) { if (st_.closePlugin) st_.closePlugin(l); proc_.loadSlot(l, fc.getResult()); }
                                  });
        }
        if (r == 5) { if (st_.closePlugin) st_.closePlugin(l); hst.unload(l); }
        refresh();
    });
}

void LayerList::Strip::itemDropped(const SourceDetails& d) {
    dropHover = false;
    juce::PluginDescription desc;
    if (pluginFromDrag(owner.proc_, d.description, desc)) {
        owner.st_.selectLayer(index);
        if (owner.st_.closePlugin) owner.st_.closePlugin(index);
        loadIntoSlot(owner.proc_, index, desc);
    }
    repaint();
}

LayerList::LayerList(BlendaProcessor& p, EditorState& s) : proc_(p), st_(s) {
    for (int i = 0; i < kNumLayers; ++i) {
        strips_.push_back(std::make_unique<Strip>(*this, i));
        addAndMakeVisible(*strips_.back());
    }
    st_.addChangeListener(this);
}

void LayerList::refresh() { for (auto& s : strips_) s->repaint(); }

void LayerList::resized() {
    auto r = getLocalBounds().reduced(8, 4);
    r.removeFromTop(20);
    const int h = (r.getHeight() - 3 * 6) / 4;
    for (auto& s : strips_) { s->setBounds(r.removeFromTop(h)); r.removeFromTop(6); }
}

void LayerList::paint(juce::Graphics& g) { theme::drawHeader(g, getLocalBounds().reduced(12, 4).removeFromTop(18), "Slots"); }

// ================================================================ LayerSettings
LayerSettings::LayerSettings(BlendaProcessor& p, EditorState& s) : proc_(p), st_(s) {
    for (auto* k : { &vol_, &pan_, &cutoff_, &send1_, &send2_ }) addAndMakeVisible(k);
    addAndMakeVisible(seq_);
    addAndMakeVisible(fx_);
    addAndMakeVisible(open_);
    open_.onClick = [this] { if (st_.openPlugin) st_.openPlugin(st_.layer); };
    open_.setTooltip("The plugin's own window (or double-click the slot)");
    seq_.onClick = [this] { st_.selectPage(3); };
    fx_.onClick = [this] { st_.selectPage(4); };
    st_.addChangeListener(this);
    rebind();
}

void LayerSettings::rebind() {
    const int l = st_.layer;
    vol_.bind(proc_.layerParam(l, Volume));
    pan_.bind(proc_.layerParam(l, Pan));
    cutoff_.bind(proc_.layerParam(l, Transpose));
    send1_.bind(proc_.layerParam(l, Send1));
    send2_.bind(proc_.layerParam(l, Send2));
    for (auto* k : { &vol_, &pan_, &cutoff_, &send1_, &send2_ }) k->setColour2(theme::layerColour(l));
    repaint();
}

void LayerSettings::resized() {
    auto r = getLocalBounds().reduced(10, 4);
    r.removeFromTop(20);
    auto row1 = r.removeFromTop(74);
    layoutGrid(row1, 3, 74, { &vol_, &pan_, &cutoff_ });
    r.removeFromTop(18);
    auto row2 = r.removeFromTop(74);
    layoutGrid(row2.removeFromLeft(row2.getWidth() * 2 / 3), 2, 74, { &send1_, &send2_ });
    seq_.setBounds(row2.removeFromTop(34).reduced(6, 3));
    fx_.setBounds(row2.removeFromTop(34).reduced(6, 3));
    r.removeFromTop(8);
    open_.setBounds(r.removeFromTop(32).reduced(6, 0));
}

void LayerSettings::paint(juce::Graphics& g) {
    auto r = getLocalBounds().reduced(12, 4);
    theme::drawHeader(g, r.removeFromTop(18), "Slot " + juce::String(st_.layer + 1) + " settings");
    theme::drawHeader(g, getLocalBounds().reduced(12, 4).withTrimmedTop(20 + 74).removeFromTop(18), "Sends");
}

// ================================================================ InstrumentBrowser
InstrumentBrowser::InstrumentBrowser(BlendaProcessor& p, EditorState& s) : proc_(p), st_(s) {
    search_.setTextToShowWhenEmpty("Search instruments", theme::textDim);
    search_.onTextChange = [this] { rebuild(); };
    addAndMakeVisible(search_);
    list_.setRowHeight(26);
    list_.setColour(juce::ListBox::backgroundColourId, theme::panel);
    addAndMakeVisible(list_);
    load_.onClick = [this] {
        const int r = list_.getSelectedRow();
        if (r >= 0 && r < int(rows_.size()) && !rows_[size_t(r)].header) proc_.loadPresetIntoLayer(rows_[size_t(r)].preset, st_.layer);
    };
    addAndMakeVisible(load_);
    openCategory_ = "Pianos";
    rebuild();
}

void InstrumentBrowser::refresh() {
    load_.setButtonText("LOAD TO LAYER " + juce::String(st_.layer + 1));
    load_.setColour(juce::TextButton::buttonColourId, theme::layerColour(st_.layer).withAlpha(0.35f));
}

void InstrumentBrowser::rebuild() {
    rows_.clear();
    auto& lib = proc_.presets();
    const auto text = search_.getText().trim();
    if (text.isNotEmpty()) {
        for (int i : lib.search(text)) rows_.push_back({ false, lib[i].preset.category, i });
    } else {
        for (const auto& c : categories()) {
            rows_.push_back({ true, c.name, -1 });
            if (openCategory_ == c.name)
                for (int i : lib.inCategory(c.name)) rows_.push_back({ false, c.name, i });
        }
    }
    list_.updateContent();
    list_.repaint();
}

int InstrumentBrowser::getNumRows() { return int(rows_.size()); }

void InstrumentBrowser::paintListBoxItem(int row, juce::Graphics& g, int w, int h, bool selected) {
    if (row < 0 || row >= int(rows_.size())) return;
    const auto& r = rows_[size_t(row)];
    if (r.header) {
        const bool open = r.category == openCategory_;
        g.setColour(open ? theme::panelHi.brighter(0.06f) : theme::panel);
        g.fillRect(0, 0, w, h);
        const auto img = artImage(artFor(r.category));
        if (img.isValid()) g.drawImage(img, juce::Rectangle<float>(6.f, 2.f, float(h - 4), float(h - 4)), juce::RectanglePlacement::centred);
        g.setColour(open ? theme::accent : theme::text);
        g.setFont(theme::font(12.5f, true));
        g.drawText(r.category, h + 10, 0, w - h - 30, h, juce::Justification::centredLeft, true);
        g.setColour(theme::textDim);
        g.drawText(open ? "-" : "+", w - 22, 0, 16, h, juce::Justification::centred);
    } else {
        g.setColour(selected ? theme::layerColour(st_.layer).withAlpha(0.3f) : theme::panel);
        g.fillRect(0, 0, w, h);
        const auto& p = proc_.presets()[r.preset];
        g.setColour(theme::text);
        g.setFont(theme::font(12.5f));
        g.drawText(juce::String(p.preset.name), 34, 0, w - 40, h, juce::Justification::centredLeft, true);
        if (!p.factory) { g.setColour(theme::accent); g.drawText("*", 20, 0, 12, h, juce::Justification::centred); }
    }
    g.setColour(theme::line.withAlpha(0.5f));
    g.drawHorizontalLine(h - 1, 0.f, float(w));
}

void InstrumentBrowser::listBoxItemClicked(int row, const juce::MouseEvent&) {
    if (row < 0 || row >= int(rows_.size())) return;
    if (rows_[size_t(row)].header) {
        openCategory_ = openCategory_ == rows_[size_t(row)].category ? juce::String() : rows_[size_t(row)].category;
        rebuild();
        for (int i = 0; i < int(rows_.size()); ++i)
            if (rows_[size_t(i)].header && rows_[size_t(i)].category == openCategory_) list_.scrollToEnsureRowIsOnscreen(std::min(int(rows_.size()) - 1, i + 8));
    }
}

void InstrumentBrowser::selectedRowsChanged(int row) {
    // clicking or moving through the list with the arrow keys plays a short preview of the sound
    if (st_.preview && row >= 0 && row < int(rows_.size()) && !rows_[size_t(row)].header) proc_.previewPreset(rows_[size_t(row)].preset, false);
}

juce::var InstrumentBrowser::getDragSourceDescription(const juce::SparseSet<int>& rows) {
    if (rows.isEmpty()) return {};
    const int r = rows[0];
    return r >= 0 && r < int(rows_.size()) && !rows_[size_t(r)].header ? soundDragDescription(rows_[size_t(r)].preset) : juce::var();
}

void InstrumentBrowser::listBoxItemDoubleClicked(int row, const juce::MouseEvent&) {
    if (row >= 0 && row < int(rows_.size()) && !rows_[size_t(row)].header) proc_.loadPresetIntoLayer(rows_[size_t(row)].preset, st_.layer);
}

void InstrumentBrowser::resized() {
    auto r = getLocalBounds().reduced(8, 4);
    r.removeFromTop(20);
    search_.setBounds(r.removeFromTop(26));
    r.removeFromTop(6);
    load_.setBounds(r.removeFromBottom(30));
    r.removeFromBottom(6);
    list_.setBounds(r);
    refresh();
}

void InstrumentBrowser::paint(juce::Graphics& g) {
    theme::drawHeader(g, getLocalBounds().reduced(12, 4).removeFromTop(18), "Instruments");
    g.setColour(theme::textDim);
    g.setFont(theme::font(10.f));
    g.drawText("click: preview · double-click or drag to a layer: load", getLocalBounds().reduced(12, 4).removeFromTop(18), juce::Justification::centredRight);
}

// ================================================================ MacroBar
MacroBar::MacroBar(BlendaProcessor& p) : proc_(p) {
    for (int m = 0; m < engine::Synth::kMacros; ++m) {
        knobs_.push_back(std::make_unique<Knob>(p.macroName(m)));
        knobs_.back()->bind(p.globalParam(GlobalParam(Macro1 + m)));
        knobs_.back()->setColour2(theme::accent);
        addAndMakeVisible(*knobs_.back());
    }
}

void MacroBar::refresh() { for (int m = 0; m < engine::Synth::kMacros; ++m) knobs_[size_t(m)]->setName2(proc_.macroName(m).toUpperCase()); }

void MacroBar::resized() {
    auto r = getLocalBounds().reduced(16, 4);
    r.removeFromLeft(90);
    std::vector<juce::Component*> items;
    for (auto& k : knobs_) items.push_back(k.get());
    layoutGrid(r, 8, r.getHeight(), items, 12);
}

void MacroBar::paint(juce::Graphics& g) {
    g.fillAll(theme::panel);
    g.setColour(theme::line);
    g.drawHorizontalLine(0, 0.f, float(getWidth()));
    g.setColour(theme::textDim);
    g.setFont(theme::font(11.f, true));
    g.drawText("SOUND", 18, getHeight() / 2 - 16, 80, 16, juce::Justification::centredLeft);
    g.drawText("CONTROLS", 18, getHeight() / 2, 80, 16, juce::Justification::centredLeft);
}

// ================================================================ KeyboardArea
KeyboardArea::KeyboardArea(BlendaProcessor& p) : proc_(p), keys_(p.keyboard(), juce::MidiKeyboardComponent::horizontalKeyboard) {
    keys_.setAvailableRange(21, 108);
    keys_.setOctaveForMiddleC(4);
    keys_.setColour(juce::MidiKeyboardComponent::keyDownOverlayColourId, theme::accent.withAlpha(0.7f));
    keys_.setColour(juce::MidiKeyboardComponent::mouseOverKeyOverlayColourId, theme::accent.withAlpha(0.25f));
    addAndMakeVisible(keys_);
}

void KeyboardArea::resized() {
    auto r = getLocalBounds();
    r.removeFromTop(14);   // zone bars
    keys_.setBounds(r);
    keys_.setKeyWidth(float(r.getWidth()) / 52.f);
}

void KeyboardArea::paint(juce::Graphics& g) {
    g.fillAll(theme::bg);
    // each layer's key zone above the keys
    auto& st = proc_.synth().params();
    for (int l = 0; l < kNumLayers; ++l) {
        if (st.layer(l, On) < 0.5f) continue;
        const int lo = std::max(21, int(st.layer(l, KeyLo))), hi = std::min(108, int(st.layer(l, KeyHi)));
        if (hi < lo) continue;
        const float x0 = keys_.getKeyStartPosition(lo) + float(keys_.getX());
        const float x1 = keys_.getKeyStartPosition(hi) + keys_.getKeyWidth() * (juce::MidiMessage::isMidiNoteBlack(hi) ? 0.7f : 1.f) + float(keys_.getX());
        g.setColour(theme::layerColour(l).withAlpha(0.85f));
        g.fillRoundedRectangle(x0, 1.f + float(l) * 3.f, x1 - x0, 2.5f, 1.f);
    }
}

} // namespace blenda::desktop

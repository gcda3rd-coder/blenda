// SPDX-License-Identifier: AGPL-3.0-or-later
// Blenda - Copyright (C) 2026 the Blenda authors (see AUTHORS).
// Free software under the GNU Affero General Public License v3 or later; see LICENSE.
#include "Pages.h"

#include <map>

#include "blenda/engine/Engines.h"

namespace blenda::desktop {

using namespace params;

namespace {
void section(juce::Graphics& g, juce::Rectangle<int> r, const juce::String& title, juce::Colour c = theme::textDim) {
    theme::drawPanel(g, r.toFloat(), theme::panelHi.withAlpha(0.6f));
    g.setColour(c);
    g.setFont(theme::font(10.5f, true));
    g.drawText(title.toUpperCase(), r.reduced(10, 4).removeFromTop(14), juce::Justification::centredLeft);
}

// What each effect's three controls do.
const char* const kFxLabels[][3] = {
    { "", "", "" },                          // Off
    { "DEPTH", "RATE", "-" },                // Chorus
    { "DEPTH", "RATE", "-" },                // Ensemble
    { "DEPTH", "RATE", "FEEDBACK" },         // Phaser
    { "DEPTH", "RATE", "FEEDBACK" },         // Flanger
    { "DRIVE", "ASYMMETRY", "TONE" },        // Drive
    { "AMOUNT", "SPEED", "OUTPUT" },         // Compressor
    { "FEEDBACK", "TIME", "TONE" },          // Delay
    { "SIZE", "PREDELAY", "BRIGHTNESS" },    // Reverb
    { "SPEED", "-", "HORN/DRUM" },           // Rotary
    { "DEPTH", "RATE", "SHAPE" },            // Tremolo
    { "DEPTH", "RATE", "SHAPE" },            // Auto-Pan
    { "CRUSH", "DOWNSAMPLE", "TONE" },       // Bitcrush
    { "CUTOFF", "LFO RATE", "RESONANCE" },   // Filter
};
} // namespace

// ================================================================ SOUNDS
SoundsPage::SoundsPage(BlendaProcessor& p, EditorState& s) : Page(p, s) {
    list_.setRowHeight(30);
    addAndMakeVisible(list_);
    whole_.setTooltip("Off: a sound goes into the selected layer slot and the other slots are kept. "
                      "On: the sound replaces all four layers.");
    whole_.onClick = [this] { st_.wholeSound = whole_.getToggleState(); rebind(); };
    preview_.setTooltip("Play a short preview when you click a sound or move through the list with the arrow keys");
    preview_.setToggleState(true, juce::dontSendNotification);
    preview_.onClick = [this] { st_.preview = preview_.getToggleState(); if (!st_.preview) proc_.stopPreview(); };
    target_.setFont(theme::font(11.f, true));
    target_.setJustificationType(juce::Justification::centredLeft);
    for (auto* c : { (juce::Component*) &whole_, (juce::Component*) &preview_, (juce::Component*) &target_ }) addAndMakeVisible(*c);
    showCategory("Pianos");
    rebind();
}

void SoundsPage::rebind() {
    whole_.setToggleState(st_.wholeSound, juce::dontSendNotification);
    target_.setText(st_.wholeSound ? "Click loads the whole sound (all layers)"
                                   : "Click loads into layer " + juce::String(st_.layer + 1) + "  ·  or drag a sound onto any layer",
                    juce::dontSendNotification);
    target_.setColour(juce::Label::textColourId, st_.wholeSound ? theme::accent : theme::layerColour(st_.layer));
}

void SoundsPage::selectedRowsChanged(int row) {
    if (suppressPreview_ || !st_.preview || row < 0 || row >= presets_.size()) return;
    proc_.previewPreset(presets_[row], st_.wholeSound);
}

juce::var SoundsPage::getDragSourceDescription(const juce::SparseSet<int>& rows) {
    if (rows.isEmpty() || rows[0] < 0 || rows[0] >= presets_.size()) return {};
    return soundDragDescription(presets_[rows[0]]);
}

void SoundsPage::showCategory(const juce::String& c) {
    category_ = c;
    presets_ = proc_.presets().inCategory(c);
    list_.updateContent();
    suppressPreview_ = true;
    list_.deselectAllRows();
    suppressPreview_ = false;
    repaint();
}

void SoundsPage::resized() {
    auto r = getLocalBounds().reduced(10);
    auto grid = r.removeFromLeft(r.getWidth() * 58 / 100);
    tiles_.clear();
    const int cols = 5, rows = 5, gap = 6;
    const int tw = (grid.getWidth() - gap * (cols - 1)) / cols, th = (grid.getHeight() - gap * (rows - 1)) / rows;
    for (int i = 0; i < int(categories().size()); ++i)
        tiles_.push_back({ grid.getX() + (i % cols) * (tw + gap), grid.getY() + (i / cols) * (th + gap), tw, th });
    r.removeFromLeft(10);
    r.removeFromTop(26);
    auto opts = r.removeFromTop(24);
    whole_.setBounds(opts.removeFromLeft(160));
    preview_.setBounds(opts.removeFromLeft(150));
    target_.setBounds(r.removeFromTop(20));
    r.removeFromTop(4);
    list_.setBounds(r);
}

void SoundsPage::paint(juce::Graphics& g) {
    for (size_t i = 0; i < tiles_.size(); ++i) {
        const auto& c = categories()[i];
        const bool sel = category_ == c.name;
        auto t = tiles_[i].toFloat();
        theme::drawPanel(g, t, sel ? theme::panelHi.brighter(0.08f) : theme::panelHi, 8.f);
        if (sel) { g.setColour(theme::accent); g.drawRoundedRectangle(t.reduced(0.5f), 8.f, 1.5f); }
        const auto img = artImage(c.art);
        auto pic = t.reduced(8.f).withTrimmedBottom(16.f);
        if (img.isValid()) g.drawImage(img, pic, juce::RectanglePlacement::centred);
        g.setColour(sel ? theme::accent : theme::text);
        g.setFont(theme::font(9.5f, true));
        g.drawFittedText(c.name, t.removeFromBottom(18.f).reduced(2.f, 0.f).toNearestInt(), juce::Justification::centred, 1, 0.8f);
    }
    auto head = getLocalBounds().reduced(10).withTrimmedLeft(getLocalBounds().reduced(10).getWidth() * 58 / 100 + 10).removeFromTop(22);
    g.setColour(theme::accent);
    g.setFont(theme::font(14.f, true));
    g.drawText(category_.toUpperCase(), head, juce::Justification::centredLeft);
    g.setColour(theme::textDim);
    g.setFont(theme::font(10.f));
    g.drawText(juce::String(presets_.size()) + " sounds", head, juce::Justification::centredRight);
}

void SoundsPage::mouseUp(const juce::MouseEvent& e) {
    for (size_t i = 0; i < tiles_.size(); ++i)
        if (tiles_[i].contains(e.getPosition())) showCategory(categories()[i].name);
}

void SoundsPage::paintListBoxItem(int row, juce::Graphics& g, int w, int h, bool selected) {
    if (row < 0 || row >= presets_.size()) return;
    const auto& e = proc_.presets()[presets_[row]];
    const bool current = presets_[row] == proc_.currentPreset();
    g.setColour(selected || current ? theme::accent.withAlpha(current ? 0.3f : 0.18f) : (row % 2 ? theme::panel : theme::panelHi));
    g.fillRect(0, 0, w, h);
    g.setColour(theme::text);
    g.setFont(theme::font(13.f, current));
    g.drawText(juce::String(e.preset.name), 10, 0, w / 2, h, juce::Justification::centredLeft, true);
    juce::String tags;
    for (const auto& t : e.preset.tags) tags << (tags.isEmpty() ? "" : ", ") << juce::String(t);
    g.setColour(theme::textDim);
    g.setFont(theme::font(10.5f));
    const int layers = e.preset.numLayersUsed();
    g.drawText(tags + "   " + juce::String(layers) + (layers == 1 ? " layer" : " layers"), w / 2, 0, w / 2 - 8, h, juce::Justification::centredRight, true);
}

void SoundsPage::listBoxItemClicked(int row, const juce::MouseEvent&) {
    if (row < 0 || row >= presets_.size()) return;
    if (st_.wholeSound) proc_.loadPreset(presets_[row]);
    else {
        // into the selected slot only; the other layers keep their sounds
        proc_.loadPresetIntoLayer(presets_[row], st_.layer);
        proc_.synth().params().setLayer(st_.layer, On, 1.f);
    }
    list_.repaint();
}

// ================================================================ INSTRUMENT
Knob* InstrumentPage::knob(LayerParam p, const juce::String& name) {
    knobs_.emplace_back(p, std::make_unique<Knob>(name));
    addChildComponent(*knobs_.back().second);
    return knobs_.back().second.get();
}

Choice* InstrumentPage::choice(LayerParam p, const juce::String& name) {
    choices_.emplace_back(p, std::make_unique<Choice>(name));
    addChildComponent(*choices_.back().second);
    return choices_.back().second.get();
}

InstrumentPage::InstrumentPage(BlendaProcessor& p, EditorState& s) : Page(p, s) {
    addAndMakeVisible(engine_);
    addAndMakeVisible(source_);
    source_.onChange = [this] {
        const int id = source_.getSelectedId();
        if (id <= 0) return;
        auto* prm = proc_.layerParam(st_.layer, Source);
        prm->setValueNotifyingHost(prm->convertTo0to1(float(id - 1)));
    };
    for (auto* b : { &tabSource_, &tabFilter_, &tabMod_ }) {
        b->setClickingTogglesState(false);
        addAndMakeVisible(b);
    }
    tabSource_.onClick = [this] { sub_ = 0; resized(); repaint(); };
    tabFilter_.onClick = [this] { sub_ = 1; resized(); repaint(); };
    tabMod_.onClick = [this] { sub_ = 2; resized(); repaint(); };
    addChildComponent(sync_);
    // source: analog
    choice(O1Wave, "OSC 1"); knob(O1Pw, "PW 1"); knob(O1Level, "LEVEL 1"); knob(O1Octave, "OCTAVE");
    choice(O2Wave, "OSC 2"); knob(O2Pw, "PW 2"); knob(O2Level, "LEVEL 2"); knob(O2Semi, "SEMI 2"); knob(O2Fine, "FINE 2");
    knob(FmAmount, "CROSS MOD"); knob(SubLevel, "SUB"); choice(SubOct, "SUB OCT"); knob(NoiseLevel, "NOISE");
    // source: other engines
    for (int k = 0; k < 8; ++k) knob(LayerParam(E1 + k), "E" + juce::String(k + 1));
    // voice
    knob(Unison, "UNISON"); knob(UniDetune, "DETUNE"); knob(UniSpread, "SPREAD"); knob(Drift, "DRIFT");
    choice(PolyMode, "VOICE MODE"); knob(Voices, "VOICES"); knob(Glide, "GLIDE"); knob(BendRange, "BEND");
    knob(Transpose, "TRANSPOSE"); knob(Fine, "FINE");
    // filter and envelopes
    choice(FiltType, "FILTER"); knob(Cutoff, "CUTOFF"); knob(Reso, "RESONANCE"); knob(FiltDrive, "DRIVE");
    knob(KeyTrack, "KEY TRACK"); knob(FEnvAmt, "ENV AMOUNT"); knob(VelToCut, "VEL > CUTOFF");
    knob(AAttack, "ATTACK"); knob(ADecay, "DECAY"); knob(ASustain, "SUSTAIN"); knob(ARelease, "RELEASE"); knob(VelToAmp, "VELOCITY");
    knob(FAttack, "ATTACK"); knob(FDecay, "DECAY"); knob(FSustain, "SUSTAIN"); knob(FRelease, "RELEASE");
    // modulation
    choice(L1Shape, "LFO 1"); knob(L1Rate, "RATE"); knob(L1Delay, "FADE IN"); knob(L1Pitch, "> PITCH"); knob(L1Cutoff, "> CUTOFF");
    knob(L1Amp, "> AMP"); knob(L1Pw, "> PW");
    choice(L2Shape, "LFO 2"); knob(L2Rate, "RATE"); choice(L2Dest, "DESTINATION"); knob(L2Amount, "AMOUNT");
    knob(ModVib, "WHEEL > VIB"); knob(ModCut, "WHEEL > CUT"); knob(AtCut, "PRESS > CUT"); knob(AtAmp, "PRESS > AMP");
    rebind();
}

void InstrumentPage::rebind() {
    const int l = st_.layer;
    for (auto& [p, k] : knobs_) { k->bind(proc_.layerParam(l, p)); k->setColour2(theme::layerColour(l)); }
    for (auto& [p, c] : choices_) c->bind(proc_.layerParam(l, p));
    engine_.bind(proc_.layerParam(l, params::Engine));
    sync_.bind(proc_.layerParam(l, O2Sync));
    sync_.setOnColour(theme::layerColour(l));
    lastEngine_ = -1;
    refresh();
}

void InstrumentPage::rebuildSources() {
    const int l = st_.layer;
    const int eng = int(proc_.synth().params().layer(l, params::Engine) + 0.5f);
    source_.clear(juce::dontSendNotification);
    auto& bank = proc_.bank();
    if (eng == engine::kGranular) {
        juce::PopupMenu* root = source_.getRootMenu();
        juce::PopupMenu tables;
        for (int t = 0; t < engine::numGrainTables(); ++t) tables.addItem(t + 1, engine::grainTableName(t));
        root->addSubMenu("Built-in sources", tables);
        juce::String cat;
        juce::PopupMenu sub;
        for (int i = 0; i <= bank.numInstruments(); ++i) {
            if (i == bank.numInstruments() || (i > 0 && juce::String(bank.instrument(i).category) != cat)) {
                if (sub.getNumItems() > 0) root->addSubMenu(cat, sub);
                sub = {};
            }
            if (i == bank.numInstruments()) break;
            cat = bank.instrument(i).category;
            sub.addItem(engine::numGrainTables() + i + 1, bank.instrument(i).name);
        }
    } else if (eng == engine::kSample) {
        juce::PopupMenu* root = source_.getRootMenu();
        juce::String cat;
        juce::PopupMenu sub;
        for (int i = 0; i <= bank.numInstruments(); ++i) {
            if (i == bank.numInstruments() || (i > 0 && juce::String(bank.instrument(i).category) != cat)) {
                if (sub.getNumItems() > 0) root->addSubMenu(cat, sub);
                sub = {};
            }
            if (i == bank.numInstruments()) break;
            cat = bank.instrument(i).category;
            sub.addItem(i + 1, bank.instrument(i).name);
        }
        if (bank.numInstruments() == 0) source_.setTextWhenNothingSelected("No library found: use LIBRARY (top right)");
    }
    source_.setEnabled(eng == engine::kSample || eng == engine::kGranular);
    if (!source_.isEnabled()) source_.setTextWhenNothingSelected(juce::String(kEngine[std::clamp(eng, 0, 7)]) + " engine (built in)");
}

void InstrumentPage::refresh() {
    const int l = st_.layer;
    const int eng = int(proc_.synth().params().layer(l, params::Engine) + 0.5f);
    if (eng != lastEngine_ || proc_.bank().numInstruments() != lastBankSize_) {
        lastEngine_ = eng;
        lastBankSize_ = proc_.bank().numInstruments();
        rebuildSources();
        for (auto& [p, k] : knobs_)   // engine controls take their engine's names
            if (p >= E1 && p <= E8) {
                const juce::String n = engine::engineControlName(eng, int(p - E1));
                k->setName2(n.toUpperCase());
            }
        resized();
    }
    const int src = int(proc_.synth().params().layer(l, Source) + 0.5f);
    if (source_.getSelectedId() != src + 1 && source_.isEnabled()) source_.setSelectedId(src + 1, juce::dontSendNotification);
    tabSource_.setToggleState(sub_ == 0, juce::dontSendNotification);
    tabFilter_.setToggleState(sub_ == 1, juce::dontSendNotification);
    tabMod_.setToggleState(sub_ == 2, juce::dontSendNotification);
    for (auto& [p, k] : knobs_) if (k->isVisible()) k->repaint();
}

void InstrumentPage::resized() {
    auto r = getLocalBounds().reduced(10);
    auto head = r.removeFromTop(64);
    head.removeFromLeft(74);   // picture
    auto names = head.removeFromLeft(head.getWidth() / 2);
    (void)names;
    engine_.setBounds(head.removeFromLeft(130).reduced(4, 6));
    source_.setBounds(head.reduced(4, 20).withTrimmedTop(6));
    r.removeFromTop(6);
    auto tabs = r.removeFromTop(28);
    const int tw = tabs.getWidth() / 3;
    tabSource_.setBounds(tabs.removeFromLeft(tw).reduced(2, 0));
    tabFilter_.setBounds(tabs.removeFromLeft(tw).reduced(2, 0));
    tabMod_.setBounds(tabs.reduced(2, 0));
    r.removeFromTop(8);
    for (auto& [p, k] : knobs_) k->setVisible(false);
    for (auto& [p, c] : choices_) c->setVisible(false);
    sync_.setVisible(false);
    auto K = [this](LayerParam p) -> juce::Component* { for (auto& [q, k] : knobs_) if (q == p) { k->setVisible(true); return k.get(); } return nullptr; };
    auto C = [this](LayerParam p) -> juce::Component* { for (auto& [q, c] : choices_) if (q == p) { c->setVisible(true); return c.get(); } return nullptr; };
    const int eng = std::max(0, lastEngine_);
    const int rowH = 70, sectionHead = 20;
    auto rows = [&](juce::Rectangle<int>& area, int n) { auto a = area.removeFromTop(sectionHead + n * (rowH + 4)); area.removeFromTop(8); return a.withTrimmedTop(sectionHead).reduced(8, 0); };
    if (sub_ == 0) {
        if (eng == engine::kAnalog) {
            auto a = rows(r, 2);
            layoutGrid(a, 7, rowH, { C(O1Wave), K(O1Pw), K(O1Level), K(O1Octave), K(SubLevel), C(SubOct), K(NoiseLevel),
                                     C(O2Wave), K(O2Pw), K(O2Level), K(O2Semi), K(O2Fine), &sync_, K(FmAmount) });
            sync_.setVisible(true);
        } else {
            auto a = rows(r, 2);
            layoutGrid(a, 4, rowH, { K(E1), K(E2), K(E3), K(E4), K(E5), K(E6), K(E7), K(E8) });
        }
        auto v = rows(r, 2);
        layoutGrid(v, 5, rowH, { K(Unison), K(UniDetune), K(UniSpread), K(Drift), K(Transpose), C(PolyMode), K(Voices), K(Glide), K(BendRange), K(Fine) });
    } else if (sub_ == 1) {
        auto f = rows(r, 1);
        layoutGrid(f, 7, rowH, { C(FiltType), K(Cutoff), K(Reso), K(FiltDrive), K(KeyTrack), K(FEnvAmt), K(VelToCut) });
        auto a = rows(r, 1);
        layoutGrid(a, 5, rowH, { K(AAttack), K(ADecay), K(ASustain), K(ARelease), K(VelToAmp) });
        auto e = rows(r, 1);
        layoutGrid(e, 5, rowH, { K(FAttack), K(FDecay), K(FSustain), K(FRelease) });
    } else {
        auto l1 = rows(r, 1);
        layoutGrid(l1, 7, rowH, { C(L1Shape), K(L1Rate), K(L1Delay), K(L1Pitch), K(L1Cutoff), K(L1Amp), K(L1Pw) });
        auto l2 = rows(r, 1);
        layoutGrid(l2, 7, rowH, { C(L2Shape), K(L2Rate), C(L2Dest), K(L2Amount) });
        auto pf = rows(r, 1);
        layoutGrid(pf, 7, rowH, { K(ModVib), K(ModCut), K(AtCut), K(AtAmp) });
    }
}

void InstrumentPage::paint(juce::Graphics& g) {
    const int l = st_.layer;
    auto r = getLocalBounds().reduced(10);
    auto head = r.removeFromTop(64);
    theme::drawPanel(g, head.toFloat(), theme::panelHi);
    const auto img = artImage(artFor(proc_.layerCategory(l)));
    if (img.isValid()) g.drawImage(img, head.removeFromLeft(70).reduced(4).toFloat(), juce::RectanglePlacement::centred);
    else head.removeFromLeft(70);
    auto names = head.removeFromLeft(head.getWidth() / 2);
    g.setColour(theme::layerColour(l));
    g.setFont(theme::font(10.5f, true));
    g.drawText("LAYER " + juce::String(l + 1), names.removeFromTop(26).withTrimmedTop(8), juce::Justification::centredLeft);
    g.setColour(theme::text);
    g.setFont(theme::font(17.f, true));
    g.drawText(proc_.layerTitle(l), names.removeFromTop(26), juce::Justification::centredLeft, true);
    g.setColour(theme::textDim);
    g.setFont(theme::font(10.5f));
    g.drawText("SOURCE", head.reduced(4, 4).withTrimmedLeft(134).removeFromTop(14), juce::Justification::centredLeft);
    // section frames
    r.removeFromTop(6 + 28 + 8);
    const int rowH = 70, sectionHead = 20;
    auto frame = [&](int n, const juce::String& t) {
        auto a = r.removeFromTop(sectionHead + n * (rowH + 4));
        r.removeFromTop(8);
        section(g, a.expanded(0, 2), t, theme::layerColour(l));
    };
    if (sub_ == 0) {
        frame(2, lastEngine_ == engine::kAnalog ? "Oscillators" : juce::String(kEngine[std::clamp(lastEngine_, 0, 7)]) + " engine");
        frame(2, "Voice");
    } else if (sub_ == 1) {
        frame(1, "Filter"); frame(1, "Amp envelope"); frame(1, "Filter envelope");
    } else {
        frame(1, "LFO 1 (per voice)"); frame(1, "LFO 2"); frame(1, "Wheel and pressure");
    }
}

// ================================================================ MIX
MixPage::MixPage(BlendaProcessor& p, EditorState& s) : Page(p, s) {
    for (int l = 0; l < kNumLayers; ++l) {
        auto& st = strips_[l];
        st.fader.setSliderStyle(juce::Slider::LinearVertical);
        st.fader.setTextBoxStyle(juce::Slider::TextBoxBelow, true, 60, 16);
        st.fader.setColour(juce::Slider::rotarySliderFillColourId, theme::layerColour(l));
        st.fader.setColour(juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
        st.att = std::make_unique<juce::SliderParameterAttachment>(*p.layerParam(l, Volume), st.fader);
        addAndMakeVisible(st.fader);
        const std::pair<Knob*, LayerParam> ks[] = { { &st.pan, Pan }, { &st.s1, Send1 }, { &st.s2, Send2 }, { &st.tr, Transpose },
                                                     { &st.lo, KeyLo }, { &st.hi, KeyHi }, { &st.vlo, VelLo }, { &st.vhi, VelHi } };
        for (auto& [k, prm] : ks) { k->bind(p.layerParam(l, prm)); k->setColour2(theme::layerColour(l)); addAndMakeVisible(k); }
        st.ch.bind(p.layerParam(l, MidiCh));
        addAndMakeVisible(st.ch);
    }
    const std::pair<Knob*, GlobalParam> gk[] = { { &revSize_, RevSize }, { &revDamp_, RevDamp }, { &revPre_, RevPredelay }, { &revLvl_, RevLevel },
                                                  { &dlyMs_, DlyMs }, { &dlyFb_, DlyFeedback }, { &dlyTone_, DlyTone }, { &dlyLvl_, DlyLevel }, { &tempo_, Tempo } };
    for (auto& [k, prm] : gk) { k->bind(p.globalParam(prm)); addAndMakeVisible(k); }
    dlyDiv_.bind(p.globalParam(DlyDiv));
    dlySync_.bind(p.globalParam(DlySync));
    addAndMakeVisible(dlyDiv_);
    addAndMakeVisible(dlySync_);
}

void MixPage::resized() {
    auto r = getLocalBounds().reduced(10);
    auto master = r.removeFromRight(190);
    const int w = r.getWidth() / kNumLayers;
    for (int l = 0; l < kNumLayers; ++l) {
        auto c = r.removeFromLeft(w).reduced(5, 0);
        c.removeFromTop(26);
        auto& st = strips_[l];
        auto top = c.removeFromTop(66);
        st.pan.setBounds(top.removeFromLeft(top.getWidth() / 2));
        st.tr.setBounds(top);
        auto mid = c.removeFromTop(66);
        st.s1.setBounds(mid.removeFromLeft(mid.getWidth() / 2));
        st.s2.setBounds(mid);
        auto bottom = c.removeFromBottom(40);
        st.ch.setBounds(bottom);
        auto zones = c.removeFromBottom(132);
        layoutGrid(zones, 2, 64, { &st.lo, &st.hi, &st.vlo, &st.vhi });
        st.fader.setBounds(c.reduced(c.getWidth() / 4, 4));
    }
    auto m = master.reduced(6, 0);
    m.removeFromTop(26);
    layoutGrid(m.removeFromTop(140), 2, 66, { &revSize_, &revDamp_, &revPre_, &revLvl_ });
    m.removeFromTop(30);
    auto d1 = m.removeFromTop(44);
    dlySync_.setBounds(d1.removeFromLeft(60).reduced(2, 12));
    dlyDiv_.setBounds(d1.reduced(4, 0));
    layoutGrid(m.removeFromTop(140), 2, 66, { &dlyMs_, &dlyFb_, &dlyTone_, &dlyLvl_ });
    tempo_.setBounds(m.removeFromTop(66).withSizeKeepingCentre(80, 66));
}

void MixPage::paint(juce::Graphics& g) {
    auto r = getLocalBounds().reduced(10);
    auto master = r.removeFromRight(190);
    const int w = r.getWidth() / kNumLayers;
    for (int l = 0; l < kNumLayers; ++l) {
        auto c = r.removeFromLeft(w).reduced(3, 0);
        theme::drawPanel(g, c.toFloat(), l == st_.layer ? theme::panelHi.brighter(0.05f) : theme::panelHi);
        g.setColour(theme::layerColour(l));
        g.fillRoundedRectangle(c.removeFromTop(4).toFloat(), 2.f);
        g.setFont(theme::font(11.5f, true));
        g.drawText("LAYER " + juce::String(l + 1) + "  " + proc_.layerTitle(l), c.removeFromTop(20).reduced(6, 0), juce::Justification::centredLeft, true);
    }
    auto m = master.reduced(3, 0);
    theme::drawPanel(g, m.toFloat(), theme::panelHi);
    g.setColour(theme::textDim);
    g.setFont(theme::font(10.5f, true));
    g.drawText("FX1  REVERB (SHARED)", m.reduced(8, 4).removeFromTop(18), juce::Justification::centredLeft);
    g.drawText("FX2  DELAY (SHARED)", m.reduced(8, 4).withTrimmedTop(26 + 140 + 4).removeFromTop(18), juce::Justification::centredLeft);
}

// ================================================================ SEQUENCE
SequencePage::SequencePage(BlendaProcessor& p, EditorState& s) : Page(p, s) {
    for (juce::Component* c : std::initializer_list<juce::Component*> { &on_, &latch_, &mode_, &rate_, &oct_, &gate_, &swing_, &len_ }) addAndMakeVisible(c);
    rebind();
}

void SequencePage::rebind() {
    const int l = st_.layer;
    on_.bind(proc_.layerParam(l, ArpOn));
    latch_.bind(proc_.layerParam(l, ArpLatch));
    mode_.bind(proc_.layerParam(l, ArpMode));
    rate_.bind(proc_.layerParam(l, ArpRate));
    oct_.bind(proc_.layerParam(l, ArpOct));
    gate_.bind(proc_.layerParam(l, ArpGate));
    swing_.bind(proc_.layerParam(l, ArpSwing));
    len_.bind(proc_.layerParam(l, ArpLength));
    for (auto* k : { &oct_, &gate_, &swing_, &len_ }) k->setColour2(theme::layerColour(l));
    on_.setOnColour(theme::layerColour(l));
    latch_.setOnColour(theme::layerColour(l));
}

void SequencePage::refresh() {
    const int s = proc_.synth().arpStep(st_.layer);
    if (s != lastStep_) { lastStep_ = s; repaint(stepArea_.expanded(4)); }
}

void SequencePage::resized() {
    auto r = getLocalBounds().reduced(10);
    r.removeFromTop(30);
    auto row = r.removeFromTop(74);
    on_.setBounds(row.removeFromLeft(100).reduced(6, 20));
    latch_.setBounds(row.removeFromLeft(90).reduced(6, 20));
    mode_.setBounds(row.removeFromLeft(130).reduced(6, 12));
    rate_.setBounds(row.removeFromLeft(110).reduced(6, 12));
    layoutGrid(row, 4, 74, { &oct_, &gate_, &swing_, &len_ });
    r.removeFromTop(40);
    stepArea_ = r.removeFromTop(150);
}

void SequencePage::paint(juce::Graphics& g) {
    const int l = st_.layer;
    const auto col = theme::layerColour(l);
    auto r = getLocalBounds().reduced(10);
    g.setColour(col);
    g.setFont(theme::font(14.f, true));
    g.drawText("LAYER " + juce::String(l + 1) + " SEQUENCER", r.removeFromTop(24), juce::Justification::centredLeft);
    g.setColour(theme::textDim);
    g.setFont(theme::font(11.f));
    g.drawText("Hold notes: the layer plays them in the pattern below, in time with the song. Click a step: off, on, accent.",
               getLocalBounds().reduced(10).withTrimmedTop(30 + 74 + 8).removeFromTop(24), juce::Justification::centredLeft);
    const int len = int(proc_.synth().params().layer(l, ArpLength));
    const bool on = proc_.synth().params().layer(l, ArpOn) > 0.5f;
    const float w = float(stepArea_.getWidth()) / 16.f;
    for (int k = 0; k < 16; ++k) {
        const int v = int(proc_.synth().params().layer(l, LayerParam(ArpS1 + k)) + 0.5f);
        auto cell = juce::Rectangle<float>(float(stepArea_.getX()) + float(k) * w, float(stepArea_.getY()), w, float(stepArea_.getHeight())).reduced(3.f);
        const bool inPattern = k < len;
        theme::drawPanel(g, cell, theme::panelHi, 5.f);
        if (inPattern && v > 0) {
            auto bar = cell.reduced(5.f);
            bar = bar.withTrimmedTop(bar.getHeight() * (v == 2 ? 0.f : 0.35f));
            g.setColour(col.withAlpha(on ? 0.9f : 0.35f));
            g.fillRoundedRectangle(bar, 4.f);
        }
        if (!inPattern) { g.setColour(theme::bg.withAlpha(0.6f)); g.fillRoundedRectangle(cell, 5.f); }
        if (k == lastStep_ && on) { g.setColour(theme::text); g.drawRoundedRectangle(cell, 5.f, 2.f); }
        g.setColour(theme::textDim);
        g.setFont(theme::font(10.f));
        g.drawText(juce::String(k + 1), cell.withTop(cell.getBottom() + 3.f).withHeight(14.f), juce::Justification::centred);
    }
}

void SequencePage::mouseUp(const juce::MouseEvent& e) {
    if (!stepArea_.contains(e.getPosition())) return;
    const int k = std::clamp(int(float(e.x - stepArea_.getX()) / (float(stepArea_.getWidth()) / 16.f)), 0, 15);
    auto* prm = proc_.layerParam(st_.layer, LayerParam(ArpS1 + k));
    const int v = (int(prm->def().minValue + prm->getValue() * 2.f + 0.5f) + 1) % 3;
    prm->beginChangeGesture();
    prm->setValueNotifyingHost(prm->convertTo0to1(float(v)));
    prm->endChangeGesture();
    repaint(stepArea_.expanded(4));
}

// ================================================================ EFFECTS
EffectsPage::EffectsPage(BlendaProcessor& p, EditorState& s) : Page(p, s) {
    for (auto* k : { &eqLow_, &eqMid_, &eqFreq_, &eqHigh_ }) addAndMakeVisible(k);
    for (auto& sl : slots_) for (juce::Component* c : std::initializer_list<juce::Component*> { &sl.type, &sl.p1, &sl.p2, &sl.p3, &sl.mix }) addAndMakeVisible(c);
    rebind();
}

void EffectsPage::rebind() {
    const int l = st_.layer;
    eqLow_.bind(proc_.layerParam(l, EqLow));
    eqMid_.bind(proc_.layerParam(l, EqMid));
    eqFreq_.bind(proc_.layerParam(l, EqMidFreq));
    eqHigh_.bind(proc_.layerParam(l, EqHigh));
    for (auto* k : { &eqLow_, &eqMid_, &eqFreq_, &eqHigh_ }) k->setColour2(theme::layerColour(l));
    const LayerParam base[3] = { Fx1Type, Fx2Type, Fx3Type };
    for (int s = 0; s < 3; ++s) {
        auto& sl = slots_[s];
        sl.type.bind(proc_.layerParam(l, base[s]));
        sl.p1.bind(proc_.layerParam(l, LayerParam(base[s] + 1)));
        sl.p2.bind(proc_.layerParam(l, LayerParam(base[s] + 2)));
        sl.p3.bind(proc_.layerParam(l, LayerParam(base[s] + 3)));
        sl.mix.bind(proc_.layerParam(l, LayerParam(base[s] + 4)));
        for (auto* k : { &sl.p1, &sl.p2, &sl.p3, &sl.mix }) k->setColour2(theme::layerColour(l));
        sl.lastType = -1;
    }
    refresh();
}

void EffectsPage::refresh() {
    const LayerParam base[3] = { Fx1Type, Fx2Type, Fx3Type };
    for (int s = 0; s < 3; ++s) {
        auto& sl = slots_[s];
        const int t = std::clamp(int(proc_.synth().params().layer(st_.layer, base[s]) + 0.5f), 0, 13);
        if (t != sl.lastType) {
            sl.lastType = t;
            sl.p1.setName2(kFxLabels[t][0]);
            sl.p2.setName2(kFxLabels[t][1]);
            sl.p3.setName2(kFxLabels[t][2]);
            for (auto* k : { &sl.p1, &sl.p2, &sl.p3, &sl.mix }) k->setEnabled(t != 0);
        }
    }
}

void EffectsPage::resized() {
    auto r = getLocalBounds().reduced(10);
    auto eq = r.removeFromTop(100).withTrimmedTop(22).reduced(8, 0);
    layoutGrid(eq.removeFromLeft(eq.getWidth() * 4 / 6), 4, 72, { &eqLow_, &eqMid_, &eqFreq_, &eqHigh_ });
    r.removeFromTop(10);
    for (auto& sl : slots_) {
        auto a = r.removeFromTop(100).withTrimmedTop(22).reduced(8, 0);
        r.removeFromTop(8);
        sl.type.setBounds(a.removeFromLeft(150).reduced(4, 14));
        layoutGrid(a, 4, 72, { &sl.p1, &sl.p2, &sl.p3, &sl.mix });
    }
}

void EffectsPage::paint(juce::Graphics& g) {
    const auto col = theme::layerColour(st_.layer);
    auto r = getLocalBounds().reduced(10);
    section(g, r.removeFromTop(100), "Layer " + juce::String(st_.layer + 1) + " EQ", col);
    r.removeFromTop(10);
    for (int s = 0; s < 3; ++s) {
        section(g, r.removeFromTop(100), "Layer " + juce::String(st_.layer + 1) + " effect " + juce::String(s + 1) + (s == 0 ? "  (in series: 1 > 2 > 3)" : ""), col);
        r.removeFromTop(8);
    }
}

} // namespace blenda::desktop

// ============================================================ PLUGINS
namespace blenda::desktop {

namespace {
class PluginWindow final : public juce::DocumentWindow {
public:
    PluginWindow(const juce::String& title, juce::AudioProcessorEditor* ed, std::function<void()> onClose)
        : juce::DocumentWindow(title, theme::panel, juce::DocumentWindow::closeButton | juce::DocumentWindow::minimiseButton),
          onClose_(std::move(onClose)) {
        setUsingNativeTitleBar(true);
        setContentOwned(ed, true);
        setResizable(ed->isResizable(), false);
        centreWithSize(getWidth(), getHeight());
        setVisible(true);
    }
    void closeButtonPressed() override { if (onClose_) juce::MessageManager::callAsync(onClose_); }

private:
    std::function<void()> onClose_;
};
} // namespace

PluginsPage::PluginsPage(BlendaProcessor& p, EditorState& s) : Page(p, s) {
    for (int l = 0; l < 4; ++l) {
        auto& r = rows_[size_t(l)];
        r.name.setColour(juce::Label::textColourId, theme::text);
        r.name.setFont(juce::FontOptions(15.f));
        r.pick.onClick = [this, l] { choose(l); };
        r.open.onClick = [this, l] { openWindow(l); };
        r.remove.onClick = [this, l] { closeWindow(l); proc_.pluginHost().unload(l); };
        for (juce::Component* c : std::initializer_list<juce::Component*> { &r.name, &r.pick, &r.open, &r.remove }) addAndMakeVisible(c);
    }
    scan_.onClick = [this] {
        juce::Component::SafePointer<PluginsPage> safe(this);   // made outside the inner lambda (MSVC can't init-capture `this` there)
        proc_.pluginHost().startScan([safe] { if (safe) safe->rebuild(); });
        startTimerHz(4);
        rebuild();
    };
    addFolder_.onClick = [this] {
        chooser_ = std::make_unique<juce::FileChooser>("Folder with VST3 plugins", juce::File(), "");
        chooser_->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectDirectories,
                              [this](const juce::FileChooser& fc) {
                                  if (fc.getResult().isDirectory()) proc_.pluginHost().addFolder(fc.getResult());
                                  rebuild();
                              });
    };
    for (juce::Component* c : std::initializer_list<juce::Component*> { &scan_, &addFolder_, &status_, &folders_ }) addAndMakeVisible(c);
    proc_.pluginHost().beforeRemove = [this](int l) { closeWindow(l); };   // never leave a window on a closed plugin
    proc_.pluginHost().onChanged = [safe = juce::Component::SafePointer<PluginsPage>(this)] {
        juce::MessageManager::callAsync([safe] { if (safe) safe->rebuild(); });
    };
    status_.setColour(juce::Label::textColourId, theme::textDim);
    folders_.setColour(juce::Label::textColourId, theme::textDim);
    folders_.setFont(juce::FontOptions(12.f));
    folders_.setJustificationType(juce::Justification::topLeft);
    rebuild();
}

PluginsPage::~PluginsPage() {
    stopTimer();
    proc_.pluginHost().beforeRemove = nullptr;
    proc_.pluginHost().onChanged = nullptr;
    for (int l = 0; l < 4; ++l) windows_[size_t(l)].reset();
}

void PluginsPage::timerCallback() {
    status_.setText(proc_.pluginHost().scanStatus(), juce::dontSendNotification);
    if (!proc_.pluginHost().scanning()) { stopTimer(); rebuild(); }
}

void PluginsPage::refresh() {}

void PluginsPage::rebuild() {
    auto& host = proc_.pluginHost();
    const int count = host.instruments().size();
    for (int l = 0; l < 4; ++l) {
        auto& r = rows_[size_t(l)];
        auto* h = host.hosted(l);
        r.name.setText(h ? h->description().name + "  (" + h->description().manufacturerName + ")"
                         : host.missing(l).isNotEmpty() ? "Not installed on this computer: " + host.missing(l)
                                                        : juce::String("Blenda sound"),
                       juce::dontSendNotification);
        r.open.setEnabled(h != nullptr && h->plugin().hasEditor());
        r.remove.setEnabled(h != nullptr || host.missing(l).isNotEmpty());
        r.pick.setEnabled(count > 0);
        if (!h) windows_[size_t(l)].reset();
    }
    scan_.setEnabled(!host.scanning());
    if (!host.scanning())
        status_.setText(host.scanStatus().isNotEmpty() ? host.scanStatus()
                        : count > 0 ? juce::String(count) + " instrument(s) found. Scan again after installing new plugins."
                                    : juce::String("Press Scan for plugins to find your VST3 instruments."),
                        juce::dontSendNotification);
    folders_.setText("Searched folders:\n" + host.searchFolders().joinIntoString("\n"), juce::dontSendNotification);
    repaint();
}

void PluginsPage::choose(int layer) {
    auto list = proc_.pluginHost().instruments();
    juce::PopupMenu menu;
    std::map<juce::String, juce::PopupMenu> byMaker;
    for (int i = 0; i < list.size(); ++i)
        byMaker[list[i].manufacturerName.isNotEmpty() ? list[i].manufacturerName : juce::String("Other")].addItem(i + 1, list[i].name);
    for (auto& [maker, sub] : byMaker) menu.addSubMenu(maker, sub);
    menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&rows_[size_t(layer)].pick),
                       [this, layer, list](int result) {
                           if (result <= 0) return;
                           closeWindow(layer);
                           juce::String error;
                           if (!proc_.pluginHost().load(layer, list[result - 1], error))
                               juce::AlertWindow::showMessageBoxAsync(juce::MessageBoxIconType::WarningIcon, "Could not load the plugin", error);
                           rebuild();
                           if (proc_.onPresetChanged) proc_.onPresetChanged();   // layer names and pictures
                       });
}

void PluginsPage::openWindow(int layer) {
    auto* h = proc_.pluginHost().hosted(layer);
    if (!h || !h->plugin().hasEditor()) return;
    if (auto& w = windows_[size_t(layer)]) { w->toFront(true); return; }
    auto* ed = h->plugin().createEditorIfNeeded();
    if (!ed) return;
    windows_[size_t(layer)] = std::make_unique<PluginWindow>("Layer " + juce::String(layer + 1) + ": " + h->description().name, ed,
                                                             [safe = juce::Component::SafePointer<PluginsPage>(this), layer] {
                                                                 if (safe) safe->closeWindow(layer);
                                                             });
}

void PluginsPage::closeWindow(int layer) { windows_[size_t(layer)].reset(); }

void PluginsPage::resized() {
    auto r = getLocalBounds().reduced(16);
    r.removeFromTop(30);
    for (int l = 0; l < 4; ++l) {
        auto row = r.removeFromTop(64).reduced(0, 6);
        row.removeFromLeft(14);
        auto& rw = rows_[size_t(l)];
        auto buttons = row.removeFromRight(390);
        rw.remove.setBounds(buttons.removeFromRight(130).reduced(3, 10));
        rw.open.setBounds(buttons.removeFromRight(120).reduced(3, 10));
        rw.pick.setBounds(buttons.removeFromRight(140).reduced(3, 10));
        rw.name.setBounds(row.withTrimmedLeft(70));
    }
    r.removeFromTop(14);
    auto bar = r.removeFromTop(34);
    scan_.setBounds(bar.removeFromLeft(160).reduced(2));
    addFolder_.setBounds(bar.removeFromLeft(130).reduced(2));
    status_.setBounds(bar.reduced(8, 0));
    folders_.setBounds(r.reduced(2, 8));
}

void PluginsPage::paint(juce::Graphics& g) {
    auto r = getLocalBounds().reduced(16);
    g.setColour(theme::text);
    g.setFont(juce::FontOptions(16.f, juce::Font::bold));
    g.drawText("YOUR VST3 INSTRUMENTS", r.removeFromTop(30), juce::Justification::centredLeft);
    for (int l = 0; l < 4; ++l) {
        auto row = r.removeFromTop(64).reduced(0, 6);
        theme::drawPanel(g, row.toFloat(), theme::panelHi);
        g.setColour(theme::layerColour(l));
        g.fillRoundedRectangle(row.removeFromLeft(6).toFloat(), 3.f);
        g.setFont(juce::FontOptions(13.f, juce::Font::bold));
        g.drawText("LAYER " + juce::String(l + 1), row.withTrimmedLeft(16).removeFromLeft(70), juce::Justification::centredLeft);
    }
    g.setColour(theme::textDim);
    g.setFont(juce::FontOptions(12.f));
    auto note = getLocalBounds().reduced(16).removeFromBottom(40);
    g.drawFittedText("A plugin replaces the layer's Blenda sound. The layer's key range, transpose, arpeggiator, EQ, effects, volume "
                     "and pan still apply. Plugins and their settings are saved with your session. Desktop only.",
                     note, juce::Justification::bottomLeft, 2);
}

} // namespace blenda::desktop

// SPDX-License-Identifier: AGPL-3.0-or-later
// Blenda - Copyright (C) 2026 the Blenda authors (see AUTHORS).
// Free software under the GNU Affero General Public License v3 or later; see LICENSE.
//
// Processor and editor tests (no host). With an output folder, also saves pictures of every page.
//   blenda_plugin_tests [screenshot folder]
#include "PluginEditor.h"
#include "PluginProcessor.h"

#include <cstdio>

using namespace blenda;
using namespace blenda::desktop;

namespace {
int failures = 0, checks = 0;
#define CHECK(c) do { ++checks; if (!(c)) { ++failures; std::printf("  FAIL line %d: %s\n", __LINE__, #c); } } while (0)

float playChord(BlendaProcessor& p, int blocks, int note = 60) {
    juce::AudioBuffer<float> buf(2, 512);
    float peak = 0.f;
    for (int k = 0; k < blocks; ++k) {
        juce::MidiBuffer midi;
        if (k == 0) for (int n : { note, note + 4, note + 7 }) midi.addEvent(juce::MidiMessage::noteOn(1, n, 0.8f), 0);
        if (k == blocks - 10) for (int n : { note, note + 4, note + 7 }) midi.addEvent(juce::MidiMessage::noteOff(1, n), 0);
        buf.clear();
        p.processBlock(buf, midi);
        peak = std::max(peak, buf.getMagnitude(0, 512));
    }
    return peak;
}

void waitForLoads(BlendaProcessor& p) {
    for (int t = 0; t < 200; ++t) {
        bool loading = false;
        for (int l = 0; l < 4; ++l) loading = loading || (p.synth().params().layer(l, params::On) > 0.5f && p.layerLoading(l));
        if (!loading) return;
        juce::MessageManager::getInstance()->runDispatchLoopUntil(50);
    }
}
} // namespace

int main(int argc, char** argv) {
    juce::ScopedJuceInitialiser_GUI init;
    const juce::File shots = argc > 1 ? juce::File::getCurrentWorkingDirectory().getChildFile(argv[1]) : juce::File();
    BlendaProcessor p;
    p.setPlayConfigDetails(0, 2, 48000.0, 512);
    p.prepareToPlay(48000.0, 512);
    std::printf("parameters %d, presets %d (factory), library %d instruments at %s\n", p.getParameters().size(), p.presets().size(),
                p.bank().numInstruments(), p.libraryFolder().getFullPathName().toRawUTF8());
    CHECK(p.getParameters().size() == params::kNumParams);
    CHECK(p.presets().size() >= 500);
    CHECK(p.presets().inCategory("Pianos").size() == 20);
    // presets play
    int silent = 0, played = 0;
    for (int i = 0; i < p.presets().size(); i += 7) {
        p.loadPreset(i);
        waitForLoads(p);
        const auto& pr = p.presets()[i].preset;
        const int note = pr.category == "Percussion" ? 36 : (pr.category.find("Bass") != std::string::npos ? 40 : 60);
        const float pk = playChord(p, 80, note);
        ++played;
        if (pk < 1e-3f) { ++silent; std::printf("  silent: %s / %s\n", pr.category.c_str(), pr.name.c_str()); }
    }
    std::printf("presets: %d played, %d silent\n", played, silent);
    CHECK(silent == 0);
    // one layer loaded from the browser, into layer 3
    p.loadPreset(p.presets().find("Pianos", "Concert Steinway"));
    p.loadPresetIntoLayer(p.presets().find("Strings", "Violins"), 2);
    waitForLoads(p);
    CHECK(p.synth().params().layer(2, params::On) > 0.5f);
    CHECK(p.layerTitle(2) == "Violin Section");
    CHECK(p.layerTitle(0) == "Steinway Grand");
    CHECK(playChord(p, 60) > 1e-3f);
    // state round trip
    juce::MemoryBlock st;
    p.getStateInformation(st);
    std::vector<float> before;
    for (auto* prm : p.getParameters()) before.push_back(prm->getValue());
    p.initPreset();
    p.setStateInformation(st.getData(), int(st.getSize()));
    int diff = 0;
    for (int i = 0; i < p.getParameters().size(); ++i) diff += std::abs(p.getParameters()[i]->getValue() - before[size_t(i)]) > 1e-5f;
    std::printf("state round trip: %d parameters differ, layer 3 is '%s'\n", diff, p.layerTitle(2).toRawUTF8());
    CHECK(diff == 0 && p.layerTitle(2) == "Violin Section");
    // user preset save
    const auto f = p.saveUserPreset("Test Piano Strings", "Pianos");
    CHECK(f.existsAsFile());
    CHECK(p.presets().find("Pianos", "Test Piano Strings") >= 0);
    f.deleteFile();
    p.presets().rescanUser();
    // editor: every page, every layer
    {
        std::unique_ptr<BlendaEditor> ed(static_cast<BlendaEditor*>(p.createEditor()));
        CHECK(ed != nullptr);
        ed->setVisible(true);
        juce::MessageManager::getInstance()->runDispatchLoopUntil(200);
        const char* names[] = { "sounds", "instrument", "mix", "sequence", "effects" };
        p.loadPreset(p.presets().find("Pianos", "Piano and Strings"));
        waitForLoads(p);
        for (int page = 0; page < 5; ++page) {
            ed->state().selectPage(page);
            for (int l : { 0, 1 }) {
                ed->state().selectLayer(l);
                juce::MessageManager::getInstance()->runDispatchLoopUntil(150);
                const auto img = ed->createComponentSnapshot(ed->getLocalBounds());
                CHECK(img.isValid());
                if (shots != juce::File() && l == (page == 1 ? 1 : 0)) {
                    shots.createDirectory();
                    juce::FileOutputStream out(shots.getChildFile(juce::String(page + 1) + "_" + names[page] + ".png"));
                    out.setPosition(0);
                    out.truncate();
                    juce::PNGImageFormat().writeImageToStream(img, out);
                }
            }
        }
        // the instrument page for each engine
        if (shots != juce::File()) {
            ed->state().selectPage(1);
            ed->state().selectLayer(0);
            p.loadPreset(p.presets().find("Classic Leads", "Mini Lead"));
            juce::MessageManager::getInstance()->runDispatchLoopUntil(300);
            juce::FileOutputStream out(shots.getChildFile("6_instrument_analog.png"));
            out.setPosition(0); out.truncate();
            juce::PNGImageFormat().writeImageToStream(ed->createComponentSnapshot(ed->getLocalBounds()), out);
            p.loadPreset(p.presets().find("Pads Moving", "Grain Storm"));
            ed->state().selectPage(3);
            p.synth().params().setLayer(0, params::ArpOn, 1.f);
            p.synth().params().setLayer(0, params::ArpS3, 2.f);
            p.synth().params().setLayer(0, params::ArpS6, 0.f);
            juce::MessageManager::getInstance()->runDispatchLoopUntil(300);
            juce::FileOutputStream out2(shots.getChildFile("4_sequence.png"));
            out2.setPosition(0); out2.truncate();
            juce::PNGImageFormat().writeImageToStream(ed->createComponentSnapshot(ed->getLocalBounds()), out2);
        }
        ed->setSize(1600, 1067);   // scaling
        juce::MessageManager::getInstance()->runDispatchLoopUntil(100);
        CHECK(ed->getWidth() == 1600);
    }
    std::printf("\n%d checks, %d failed\n", checks, failures);
    return failures == 0 ? 0 : 1;
}

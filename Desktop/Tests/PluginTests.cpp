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
    // slots: a piano into layer 1, then a guitar into layer 2 keeps the piano (the user's report)
    {
        p.initPreset();
        const int piano = p.presets().inCategory("Pianos")[0];
        const auto guitars = p.presets().inCategory("Guitars");
        const int guitar = guitars.isEmpty() ? p.presets().inCategory("Strings")[0] : guitars[0];
        p.loadPresetIntoLayer(piano, 0);
        const auto t0 = p.layerTitle(0);
        p.loadPresetIntoLayer(guitar, 1);
        waitForLoads(p);
        CHECK(p.layerTitle(0) == t0);
        CHECK(p.layerTitle(1) != t0);
        // the slots show the names of the sounds loaded into them
        CHECK(p.layerName(0) == juce::String(p.presets()[piano].preset.name));
        CHECK(p.layerName(1) == juce::String(p.presets()[guitar].preset.name));
        CHECK(p.synth().params().layer(0, params::On) > 0.5f && p.synth().params().layer(1, params::On) > 0.5f);
    }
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
    // ---- your own VST3 instruments in a layer (uses the small test instrument built next to these tests)
    {
        auto& host = p.pluginHost();
        host.addFolder(juce::File(BLENDA_TEST_TONE_VST3).getParentDirectory());
        bool done = false;
        host.startScan([&done] { done = true; });
        for (int t = 0; t < 600 && !done; ++t) juce::MessageManager::getInstance()->runDispatchLoopUntil(50);
        juce::PluginDescription tone;
        for (const auto& d : host.instruments()) if (d.name == "Blenda Test Tone") tone = d;
        std::printf("plugin scan: %s; %d instrument(s)\n", host.scanStatus().toRawUTF8(), host.instruments().size());
        CHECK(tone.name == "Blenda Test Tone");
        for (const auto& d : host.instruments()) CHECK(!d.name.equalsIgnoreCase("Blenda"));   // never itself
        p.initPreset();
        for (int l = 1; l < 4; ++l) p.synth().params().setLayer(l, params::On, 0.f);
        juce::String err;
        CHECK(host.load(0, tone, err));
        CHECK(p.layerTitle(0) == "VST3: Blenda Test Tone");
        auto playNote = [&p](int note, int blocks) {
            juce::AudioBuffer<float> buf(2, 512);
            std::vector<float> out;
            for (int k = 0; k < blocks; ++k) {
                juce::MidiBuffer midi;
                if (k == 0) midi.addEvent(juce::MidiMessage::noteOn(1, note, 0.8f), 0);
                if (k == blocks - 1) midi.addEvent(juce::MidiMessage::noteOff(1, note), 0);
                buf.clear();
                p.processBlock(buf, midi);
                out.insert(out.end(), buf.getReadPointer(0), buf.getReadPointer(0) + 512);
            }
            return out;
        };
        auto hz = [](const std::vector<float>& x, size_t from) {   // zero crossings
            int c = 0;
            for (size_t i = from + 1; i < x.size(); ++i) c += (x[i - 1] < 0.f) != (x[i] < 0.f);
            return double(c) * 0.5 * 48000.0 / double(x.size() - from);
        };
        auto peak = [](const std::vector<float>& x) { float m = 0.f; for (float v : x) m = std::max(m, std::abs(v)); return m; };
        const auto a4 = playNote(69, 40);
        std::printf("hosted test tone: peak %.3f, %.1f Hz\n", peak(a4), hz(a4, 9600));
        CHECK(peak(a4) > 0.05f);
        CHECK(std::abs(hz(a4, 9600) - 440.0) < 6.0);
        p.synth().params().setLayer(0, params::Transpose, 12.f);   // the layer's transpose reaches the plugin
        CHECK(std::abs(hz(playNote(69, 40), 9600) - 880.0) < 10.0);
        p.synth().params().setLayer(0, params::Transpose, 0.f);
        p.synth().params().setLayer(0, params::Volume, -40.f);     // and so does the layer's volume
        {   // measured after the layer's gain smoothing has settled
            const auto quiet = playNote(69, 40);
            CHECK(peak(std::vector<float>(quiet.begin() + 9600, quiet.end())) < peak(a4) * 0.05f);
        }
        p.synth().params().setLayer(0, params::Volume, 0.f);
        // the plugin's own settings are saved with the session
        host.hosted(0)->plugin().getParameters()[0]->setValueNotifyingHost(0.2f);
        juce::MemoryBlock st2;
        p.getStateInformation(st2);
        host.unload(0);
        CHECK(host.hosted(0) == nullptr && p.layerTitle(0).startsWith("VST3") == false);
        p.setStateInformation(st2.getData(), int(st2.getSize()));
        CHECK(host.hosted(0) != nullptr);
        if (host.hosted(0)) CHECK(std::abs(host.hosted(0)->plugin().getParameters()[0]->getValue() - 0.2f) < 0.01f);
        // a session whose plugin is not installed: shown as missing and kept when saved again
        juce::String js = juce::String::fromUTF8(static_cast<const char*>(st2.getData()), int(st2.getSize()));
        js = js.replace("Blenda Test Tone", "Not Installed Synth").replace("fileOrIdentifier=\\\"", "fileOrIdentifier=\\\"/nowhere/");
        p.setStateInformation(js.toRawUTF8(), int(js.getNumBytesAsUTF8()));
        std::printf("missing plugin: '%s'\n", p.layerTitle(0).toRawUTF8());
        CHECK(host.hosted(0) == nullptr && p.layerTitle(0).startsWith("Missing: Not Installed Synth"));
        juce::MemoryBlock st3;
        p.getStateInformation(st3);
        CHECK(juce::String::fromUTF8(static_cast<const char*>(st3.getData()), int(st3.getSize())).contains("Not Installed Synth"));
        // the PLUGINS page
        p.setStateInformation(st2.getData(), int(st2.getSize()));
        std::unique_ptr<BlendaEditor> ed(static_cast<BlendaEditor*>(p.createEditor()));
        ed->setVisible(true);
        ed->state().selectPage(5);
        juce::MessageManager::getInstance()->runDispatchLoopUntil(300);
        const auto img = ed->createComponentSnapshot(ed->getLocalBounds());
        CHECK(img.isValid());
        if (shots != juce::File()) {
            juce::FileOutputStream out(shots.getChildFile("7_plugins.png"));
            out.setPosition(0); out.truncate();
            juce::PNGImageFormat().writeImageToStream(img, out);
        }
        ed.reset();
        host.unload(0);
    }
    // preview: plays a sound with no MIDI, then goes quiet; the layers are not changed
    {
        p.initPreset();   // silence first: every layer off, tails finished
        for (int l = 0; l < 4; ++l) p.synth().params().setLayer(l, params::On, 0.f);
        {
            juce::AudioBuffer<float> b(2, 512);
            float tail = 0.f;
            for (int k = 0; k < 300; ++k) { juce::MidiBuffer none; b.clear(); p.processBlock(b, none); if (k > 290) tail = std::max(tail, b.getMagnitude(0, 512)); }
            CHECK(tail < 1e-4f);
        }
        const auto before = p.layerTitle(0);
        p.previewPreset(p.presets().inCategory("Strings")[0], false);
        juce::AudioBuffer<float> buf(2, 512);
        float pk = 0.f, late = 0.f;
        for (int k = 0; k < 400; ++k) {   // up to ~4 s; the preview waits for its samples to load
            juce::MidiBuffer none;
            buf.clear();
            p.processBlock(buf, none);
            pk = std::max(pk, buf.getMagnitude(0, 512));
            if (k > 380) late = std::max(late, buf.getMagnitude(0, 512));
            if (k % 20 == 0) juce::MessageManager::getInstance()->runDispatchLoopUntil(5);
        }
        std::printf("preview peak %.3f, after %.4f\n", pk, late);
        CHECK(pk > 1e-3f);
        CHECK(late < pk * 0.1f);
        CHECK(p.layerTitle(0) == before);
    }
    std::printf("\n%d checks, %d failed\n", checks, failures);
    return failures == 0 ? 0 : 1;
}

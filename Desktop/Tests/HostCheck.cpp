// SPDX-License-Identifier: AGPL-3.0-or-later
// Blenda - Copyright (C) 2026 the Blenda authors (see AUTHORS).
// Free software under the GNU Affero General Public License v3 or later; see LICENSE.
//
// Loads the BUILT plugin through JUCE's VST3 host, the way a DAW does: scan, instantiate at several sample
// rates and block sizes, play notes, automate every parameter, programs, state round trip, editor, two
// instances. Usage: blenda_host_check <Blenda.vst3> [--no-gui]
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_gui_basics/juce_gui_basics.h>

#include <cstdio>

namespace {
int failures = 0, checks = 0;
#define CHECK(c) do { ++checks; if (!(c)) { ++failures; std::printf("  FAIL line %d: %s\n", __LINE__, #c); } } while (0)

// Plays a chord for `blocks` blocks; returns the peak, or -1 if anything was not finite.
float play(juce::AudioPluginInstance& p, int block, int blocks, int note = 60) {
    juce::AudioBuffer<float> buf(2, block);
    float peak = 0.f;
    for (int k = 0; k < blocks; ++k) {
        juce::MidiBuffer midi;
        if (k == 0) for (int n : { note, note + 4, note + 7 }) midi.addEvent(juce::MidiMessage::noteOn(1, n, 0.8f), 0);
        if (k == blocks / 2) for (int n : { note, note + 4, note + 7 }) midi.addEvent(juce::MidiMessage::noteOff(1, n), std::min(3, block - 1));
        buf.clear();
        p.processBlock(buf, midi);
        for (int c = 0; c < 2; ++c)
            for (int i = 0; i < block; ++i) {
                const float s = buf.getSample(c, i);
                if (!std::isfinite(s)) return -1.f;
                peak = std::max(peak, std::abs(s));
            }
    }
    return peak;
}
} // namespace

int main(int argc, char** argv) {
    juce::ScopedJuceInitialiser_GUI init;
    if (argc < 2) { std::printf("usage: blenda_host_check <Blenda.vst3> [--no-gui]\n"); return 2; }
    const juce::String path = juce::File::getCurrentWorkingDirectory().getChildFile(argv[1]).getFullPathName();
    const bool gui = !(argc > 2 && juce::String(argv[2]) == "--no-gui");
    juce::AudioPluginFormatManager fm;
    fm.addFormat(std::make_unique<juce::VST3PluginFormat>());
    juce::OwnedArray<juce::PluginDescription> found;
    fm.getFormat(0)->findAllTypesForFile(found, path);
    std::printf("scan: %d plugin(s) in %s\n", found.size(), path.toRawUTF8());
    CHECK(found.size() == 1);
    if (found.isEmpty()) return 1;
    const auto desc = *found[0];
    std::printf("  %s by %s, %s, outputs %d, instrument %d\n", desc.name.toRawUTF8(), desc.manufacturerName.toRawUTF8(),
                desc.category.toRawUTF8(), desc.numOutputChannels, int(desc.isInstrument));
    CHECK(desc.name == "Blenda");
    CHECK(desc.isInstrument);
    juce::Random rng(7);
    for (const int srInt : { 44100, 48000, 96000 }) {
        const double sr = double(srInt);
        juce::String err;
        auto p = fm.createPluginInstance(desc, sr, 512, err);
        CHECK(p != nullptr);
        if (!p) { std::printf("  create failed: %s\n", err.toRawUTF8()); continue; }
        p->setPlayConfigDetails(0, 2, sr, 512);
        if (srInt == 48000)
            std::printf("instance: %d parameters, %d programs, editor %d\n", p->getParameters().size(), p->getNumPrograms(), int(p->hasEditor()));
        for (int block : { 1, 7, 64, 512, 4096 }) {
            p->prepareToPlay(sr, block);
            const float pk = play(*p, block, std::max(8, int(sr * 0.4) / block));
            CHECK(pk > 0.001f && pk <= 1.f);
            p->releaseResources();
        }
        p->prepareToPlay(sr, 512);
        std::printf("  %.0f Hz: notes play at every block size\n", sr);
        if (srInt == 48000) {
            // Blenda's own parameters (the host adds Bypass and Program, which are not part of the sound)
            juce::Array<juce::AudioProcessorParameter*> params;
            for (auto* prm : p->getParameters()) {
                const auto n = prm->getName(64);
                if (!n.equalsIgnoreCase("Bypass") && !n.containsIgnoreCase("program")) params.add(prm);
            }
            std::printf("  %d Blenda parameters (+%d added by the host)\n", params.size(), p->getParameters().size() - params.size());
            CHECK(params.size() == 492);
            // programs: every 25th preset plays
            int silent = 0;
            for (int prog = 0; prog < p->getNumPrograms(); prog += 25) {
                p->setCurrentProgram(prog);
                juce::MessageManager::getInstance()->runDispatchLoopUntil(prog == 0 ? 3000 : 400);   // background sample loading
                const float pk = play(*p, 512, 60, prog % 2 ? 48 : 60);
                if (pk < 0.001f) { ++silent; std::printf("  silent program %d: %s\n", prog, p->getProgramName(prog).toRawUTF8()); }
                CHECK(pk >= 0.f && pk <= 1.f);
            }
            std::printf("  programs: %d played, %d silent\n", (p->getNumPrograms() + 24) / 25, silent);
            CHECK(silent == 0);
            // automation of every parameter with random values while playing
            for (int round = 0; round < 3; ++round) {
                for (auto* prm : params) prm->setValueNotifyingHost(rng.nextFloat());
                CHECK(play(*p, 512, 30) >= 0.f);
            }
            // state round trip
            p->setCurrentProgram(30);
            juce::MessageManager::getInstance()->runDispatchLoopUntil(800);
            juce::MemoryBlock state;
            p->getStateInformation(state);
            std::vector<float> before;
            for (auto* prm : params) before.push_back(prm->getValue());
            for (auto* prm : params) prm->setValueNotifyingHost(rng.nextFloat());
            p->setStateInformation(state.getData(), int(state.getSize()));
            juce::MessageManager::getInstance()->runDispatchLoopUntil(300);
            int mismatches = 0;
            for (int i = 0; i < params.size(); ++i) {
                if (std::abs(params[i]->getValue() - before[size_t(i)]) > 1e-4f) {
                    if (mismatches < 5) std::printf("    differs: %s\n", params[i]->getName(64).toRawUTF8());
                    ++mismatches;
                }
            }
            std::printf("  state round trip: %d of %d parameters differ (state %zu bytes)\n", mismatches, params.size(), state.getSize());
            CHECK(mismatches == 0);
            CHECK(play(*p, 512, 40) > 0.001f);
            if (gui) {
                std::unique_ptr<juce::AudioProcessorEditor> ed(p->createEditorAndMakeActive());
                CHECK(ed != nullptr);
                if (ed) {
                    ed->setVisible(true);
                    juce::MessageManager::getInstance()->runDispatchLoopUntil(500);
                    std::printf("  editor opened at %dx%d and closed\n", ed->getWidth(), ed->getHeight());
                    p->editorBeingDeleted(ed.get());
                    ed.reset();
                }
            }
        }
        p->releaseResources();
    }
    {
        juce::String err;
        auto a = fm.createPluginInstance(desc, 48000.0, 256, err), b = fm.createPluginInstance(desc, 48000.0, 256, err);
        CHECK(a && b);
        if (a && b) {
            a->setPlayConfigDetails(0, 2, 48000.0, 256);
            b->setPlayConfigDetails(0, 2, 48000.0, 256);
            a->prepareToPlay(48000.0, 256);
            b->prepareToPlay(48000.0, 256);
            a->setCurrentProgram(100);
            juce::MessageManager::getInstance()->runDispatchLoopUntil(800);
            CHECK(a->getCurrentProgram() != b->getCurrentProgram());
            CHECK(play(*a, 256, 40) > 0.001f && play(*b, 256, 40) > 0.001f);
            std::printf("two instances: independent and playing\n");
        }
    }
    std::printf("\n%d checks, %d failed\n", checks, failures);
    return failures == 0 ? 0 : 1;
}

// SPDX-License-Identifier: AGPL-3.0-or-later
// Blenda - Copyright (C) 2026 the Blenda authors (see AUTHORS).
// Free software under the GNU Affero General Public License v3 or later; see LICENSE.
//
// The instrument: four layers (each its own engine, filter, envelopes, LFOs, EQ and three effects),
// shared reverb and delay sends, 8 macros that can move parameters on any layer, master volume.
// Plain C++17, no framework: the same code runs in the VST3 and the MPC edition.
#pragma once

#include "Engines.h"
#include "Layer.h"
#include "blenda/dsp/Effects.h"

#include <array>
#include <atomic>
#include <memory>
#include <vector>

namespace blenda::engine {

struct MidiEvent {
    int offset;          // sample position inside the block
    uint8_t status, d1, d2;
};

struct MacroTarget {
    int param = -1;      // flat parameter index (a layer parameter), -1 = unused
    float depth = 0.f;   // -1..1 of the parameter's full range at macro = 100%
};

class Synth {
public:
    static constexpr int kMacros = 8, kTargetsPerMacro = 4;

    Synth();
    ~Synth();
    void prepare(double sampleRate, int maxBlock);
    void reset() noexcept;
    void stopAllVoices() noexcept { for (auto& l : layers_) l.killVoices(); }   // cheap: voices only (audio thread)

    params::Store& params() noexcept { return store_; }
    const params::Store& params() const noexcept { return store_; }
    // The sample instruments used by the Sample and Granular engines. Set while audio is stopped (or
    // before prepare); the bank must outlive its use.
    void setSampleBank(const SampleBank* bank) noexcept { for (auto& e : engines_) e.setBank(bank); }

    // Macro routing (any thread). Changes are picked up at the next block.
    void setMacroTarget(int macro, int slot, MacroTarget t) noexcept;
    MacroTarget macroTarget(int macro, int slot) const noexcept;

    // Renders n samples (any n; split internally). Events must be sorted by offset. hostTempo <= 0: use the
    // Tempo parameter. hostPpq/playing: the host's song position at the block start (arpeggiator sync).
    void process(float* L, float* R, int n, const MidiEvent* events, int numEvents, double hostTempo,
                 double hostPpq = 0.0, bool hostPlaying = false) noexcept;
    int arpStep(int layer) const noexcept { return layers_[size_t(layer)].arpStepPlaying(); }

    // An outside instrument (e.g. a hosted VST3) as a layer's sound source; nullptr = Blenda's own sound.
    // Set while audio processing is suspended.
    void setExternal(int layer, ExternalSource* e) noexcept { layers_[size_t(layer)].setExternal(e); }
    void setExternalOnly(bool b) noexcept { externalOnly_ = b; for (auto& l : layers_) l.setExternalOnly(b); }   // plugin-host mode
    bool isExternalOnly() const noexcept { return externalOnly_; }
    void setOwnSound(int layer, bool b) noexcept { layers_[size_t(layer)].setOwnSound(b); }   // plays in host mode
    bool ownSound(int layer) const noexcept { return layers_[size_t(layer)].ownSound(); }
    void setOwnGain(int layer, float g) noexcept { layers_[size_t(layer)].setOwnGain(g); }
    ExternalSource* external(int layer) const noexcept { return layers_[size_t(layer)].external(); }

    // UI-thread readouts
    int activeVoices(int layer) const noexcept { return voicesActive_[size_t(layer)].load(std::memory_order_relaxed); }
    float outputPeak() const noexcept { return peak_.load(std::memory_order_relaxed); }
    float layerPeak(int layer) const noexcept { return layerPeak_[size_t(layer)].load(std::memory_order_relaxed); }

    // Effective layer values for this block (macros applied). For tests and the interface.
    const LayerSnapshot& snapshot(int layer) const noexcept { return snaps_[size_t(layer)]; }

private:
    void buildSnapshots() noexcept;
    void handle(const MidiEvent& e) noexcept;
    void renderSegment(float* L, float* R, int offset, int n, double tempo) noexcept;
    double segPpq_ = 0.0;
    bool segPlaying_ = false;

    params::Store store_;
    std::array<Layer, params::kNumLayers> layers_;
    bool externalOnly_ = false;
    std::array<Engines, params::kNumLayers> engines_;
    std::array<LayerSnapshot, params::kNumLayers> snaps_;
    std::array<std::array<std::atomic<int>, kTargetsPerMacro>, kMacros> macroParam_;
    std::array<std::array<std::atomic<float>, kTargetsPerMacro>, kMacros> macroDepth_;
    dsp::Reverb reverb_;
    dsp::StereoDelay delay_;
    std::vector<float> bufL_, bufR_, revL_, revR_, dlyL_, dlyR_, wetL_, wetR_;
    dsp::Smoother master_;
    double sr_ = 48000.0;
    int maxBlock_ = 512;
    std::array<std::atomic<int>, params::kNumLayers> voicesActive_ {};
    std::array<std::atomic<float>, params::kNumLayers> layerPeak_ {};
    std::atomic<float> peak_ { 0.f };
    float limGain_ = 1.f;
};

} // namespace blenda::engine

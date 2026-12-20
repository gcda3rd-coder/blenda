// SPDX-License-Identifier: AGPL-3.0-or-later
// Blenda - Copyright (C) 2026 the Blenda authors (see AUTHORS).
// Free software under the GNU Affero General Public License v3 or later; see LICENSE.
//
// One of the four instrument layers: its voices (poly / mono / legato, with stealing), key and velocity
// zone, MIDI channel, performance controllers, and its own EQ and effects chain (Effects.h).
#pragma once

#include "Voice.h"

#include <array>

namespace blenda::engine {

class LayerEffects;

class Layer {
public:
    static constexpr int kMaxVoices = 32;

    Layer();
    ~Layer();
    void prepare(float sampleRate, int maxBlock, int layerIndex);
    void reset() noexcept;
    void setSources(SourceSet* s) noexcept;

    bool accepts(int channel, int note, int velocity, const LayerSnapshot& s) const noexcept;
    void noteOn(int note, float velocity, const LayerSnapshot& s) noexcept;
    void noteOff(int note, const LayerSnapshot& s) noexcept;
    void allNotesOff() noexcept;
    void setSustain(bool on, const LayerSnapshot& s) noexcept;
    Performance& perf() noexcept { return perf_; }

    // Renders this layer (voices, EQ, effects, volume and pan) into L/R (overwritten), n <= maxBlock.
    void render(float* L, float* R, int n, const LayerSnapshot& s, double tempo) noexcept;
    int activeVoices() const noexcept;

private:
    float sr_ = 48000.f;
    int index_ = 0;
    std::array<Voice, kMaxVoices> voices_;
    Performance perf_;
    uint64_t counter_ = 0;
    // mono / legato note stack
    std::array<int, 16> stack_ {};
    int stackSize_ = 0;
    float lastNote_ = 60.f;
    LayerEffects* fx_ = nullptr;
    dsp::Smoother gainL_, gainR_;
};

} // namespace blenda::engine

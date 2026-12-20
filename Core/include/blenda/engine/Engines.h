// SPDX-License-Identifier: AGPL-3.0-or-later
// Blenda - Copyright (C) 2026 the Blenda authors (see AUTHORS).
// Free software under the GNU Affero General Public License v3 or later; see LICENSE.
//
// The seven non-analog engines. Each layer owns one Engines object; per-voice state lives in fixed arrays
// sized in prepare(), so nothing allocates while playing.
//   Sample    multisampled recordings: velocity layers blended smoothly, round robins, loops
//   Granular  grain clouds over built-in source tables or any sample instrument
//   Pluck     modelled string (Karplus-Strong family): pick position, pick noise, damping, body
//   Mallet    modal synthesis with measured overtone ratios (marimba, vibraphone, bells, ...)
//   FM        three-operator FM with six algorithms and a decaying modulation envelope
//   Organ     tonewheel-style additive organ, eight drawbars, key click
//   Choir     formant synthesis from measured vowel formants (bass, tenor, alto, soprano)
#pragma once

#include "SampleBank.h"
#include "Sources.h"

#include <vector>

namespace blenda::engine {

enum Engine { kAnalog = 0, kSample, kGranular, kPluck, kMallet, kFm, kOrgan, kChoir, kNumEngines };

// The meaning of the eight engine controls (E1..E8) for an engine; "" = unused.
const char* engineControlName(int engine, int control) noexcept;
// Good starting values (0..100) for E1..E8 when a layer switches to this engine.
void engineDefaults(int engine, float out[8]) noexcept;

// Built-in granular source tables (Source = 0..n-1); sample instruments follow (Source = n + instrument).
int numGrainTables() noexcept;
const char* grainTableName(int i) noexcept;
// Mallet models selected by E1.
int numMalletModels() noexcept;
const char* malletModelName(int i) noexcept;

class Engines final : public SourceSet {
public:
    Engines();
    ~Engines() override;
    void prepare(float sampleRate, int maxVoices);
    void setBank(const SampleBank* bank) noexcept { bank_ = bank; }

    void start(Voice& v, int engine, int note, float velocity, const LayerSnapshot& s) noexcept override;
    void legato(Voice& v, int engine, int note, const LayerSnapshot& s) noexcept override;
    void release(Voice& v, int engine) noexcept override;
    void stop(Voice& v, int engine) noexcept override;
    void control(Voice& v, int engine, float hz, const LayerSnapshot& s, float lfo) noexcept override;
    void render(Voice& v, int engine, float& outL, float& outR) noexcept override;

    struct State;   // per-voice engine state (Engines.cpp)

private:
    std::vector<State> st_;
    std::vector<float> strings_;   // pluck delay lines: 2 per voice
    int stringLen_ = 0;
    float sr_ = 48000.f;
    const SampleBank* bank_ = nullptr;
    uint32_t rr_ = 0;
};

} // namespace blenda::engine

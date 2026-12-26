// SPDX-License-Identifier: AGPL-3.0-or-later
// Blenda - Copyright (C) 2026 the Blenda authors (see AUTHORS).
// Free software under the GNU Affero General Public License v3 or later; see LICENSE.
//
// One playing note of one layer: a sound source (the layer's engine), filter, two envelopes, a per-voice
// LFO and the modulation routing. Renders stereo (unison voices are spread across the field).
#pragma once

#include "Snapshot.h"
#include "blenda/dsp/Envelope.h"
#include "blenda/dsp/Filters.h"
#include "blenda/dsp/Lfo.h"
#include "blenda/dsp/Oscillators.h"

namespace blenda::engine {

class SourceSet;   // the non-analog engines (Sources.h)

class Voice {
public:
    static constexpr int kMaxUnison = 7;
    static constexpr int kControlInterval = 16;   // modulation update rate (samples)

    void prepare(float sampleRate, uint32_t seed) noexcept;
    void setSources(SourceSet* s) noexcept { sources_ = s; }

    void start(int note, float velocity, float glideFromNote, const LayerSnapshot& s, bool retrigger) noexcept;
    void release() noexcept;
    void steal() noexcept { amp_.fastRelease(); stealing_ = true; }
    void kill() noexcept;

    // Adds into L/R. Returns false once the voice has finished (envelope idle).
    bool render(float* L, float* R, int n, const LayerSnapshot& s, const Performance& perf) noexcept;

    bool active() const noexcept { return amp_.active(); }
    bool releasing() const noexcept { return amp_.releasing(); }
    bool held() const noexcept { return held_; }
    // true while start() runs for a note re-struck on a voice that was still sounding (engines crossfade then)
    bool restruck() const noexcept { return restruck_; }
    void setHeld(bool h) noexcept { held_ = h; }
    int note() const noexcept { return note_; }
    uint64_t age() const noexcept { return age_; }
    void setAge(uint64_t a) noexcept { age_ = a; }
    void legatoTo(int note, const LayerSnapshot& s) noexcept;
    // the voice's current output gain (envelope x velocity x modulation)
    float outGain() const noexcept { return amp_.value() * ampMod_ * velGain_; }

    // for the engines (Sources.h)
    int slot() const noexcept { return slot_; }
    void setSlot(int s) noexcept { slot_ = s; }
    float velocity() const noexcept { return velocity_; }
    float sampleRate() const noexcept { return sr_; }
    int unison() const noexcept { return unison_; }
    float uniRatio(int u) const noexcept { return uniRatio_[u]; }   // detune of unison voice u (incl. drift)
    float panL(int u) const noexcept { return panL_[u]; }
    float panR(int u) const noexcept { return panR_[u]; }
    float voicePan() const noexcept { return voicePan_; }
    dsp::Random& rng() noexcept { return rng_; }
    bool isHeld() const noexcept { return held_; }

private:
    void controlUpdate(const LayerSnapshot& s, const Performance& perf) noexcept;
    float renderAnalog(int u, const LayerSnapshot& s) noexcept;

    float sr_ = 48000.f;
    SourceSet* sources_ = nullptr;
    dsp::Random rng_;
    dsp::Adsr amp_, filt_;
    dsp::Lfo lfo1_, lfo2_;
    dsp::LadderFilter ladderL_, ladderR_;
    dsp::Svf svfL_, svfR_;
    dsp::Oscillator o1_[kMaxUnison], o2_[kMaxUnison], sub_;

    int note_ = 60, engine_ = 0, slot_ = 0;
    float velocity_ = 1.f, notePitch_ = 60.f, glideFrom_ = 60.f, glidePos_ = 1.f;
    float lfoFade_ = 0.f, lfoValue_ = 0.f, lfo2Value_ = 0.f, panGL_ = 1.f, panGR_ = 1.f;
    LayerSnapshot modSnap_;   // engine controls with LFO2 applied (only when LFO2 targets them)
    float drift_[kMaxUnison] = {}, driftTarget_[kMaxUnison] = {};
    int unison_ = 1;
    bool held_ = false, stealing_ = false, restruck_ = false;
    uint64_t age_ = 0;
    int controlCountdown_ = 0;

    // control-rate values (updated every kControlInterval samples)
    float uniRatio_[kMaxUnison] = {}, dt1_[kMaxUnison] = {}, dt2_[kMaxUnison] = {}, dtSub_ = 0.f, panL_[kMaxUnison] = {}, panR_[kMaxUnison] = {};
    float pw1_ = 0.5f, pw2_ = 0.5f, g_ = 0.f, res_ = 0.f, drive_ = 1.f, ampMod_ = 1.f, velGain_ = 1.f, voicePan_ = 0.f;
    float baseHz_ = 261.6f;
};

} // namespace blenda::engine

// SPDX-License-Identifier: AGPL-3.0-or-later
// Blenda - Copyright (C) 2026 the Blenda authors (see AUTHORS).
// Free software under the GNU Affero General Public License v3 or later; see LICENSE.
#include "blenda/engine/Layer.h"

#include "blenda/dsp/Effects.h"

#include <vector>

namespace blenda::engine {

using namespace params;

// The layer's own EQ and three effect slots.
class LayerEffects {
public:
    void prepare(float sr, int maxBlock) {
        sr_ = sr;
        for (auto& s : slots_) s.prepare(sr);
        (void)maxBlock;
        reset();
    }
    void reset() noexcept {
        for (auto& s : slots_) s.reset();
        for (auto* b : { &lowL_, &lowR_, &midL_, &midR_, &highL_, &highR_ }) b->reset();
    }
    void process(float* L, float* R, int n, const LayerSnapshot& s, double tempo) noexcept {
        const float lo = s[EqLow], mid = s[EqMid], hi = s[EqHigh], mf = s[EqMidFreq];
        if (lo != 0.f || mid != 0.f || hi != 0.f) {
            if (lo != eqLo_ || mid != eqMid_ || hi != eqHi_ || mf != eqMf_) {
                lowL_.lowShelf(180.f, lo, sr_); lowR_ = lowL_.withState(lowR_);
                midL_.peak(mf, 0.9f, mid, sr_); midR_ = midL_.withState(midR_);
                highL_.highShelf(5000.f, hi, sr_); highR_ = highL_.withState(highR_);
                eqLo_ = lo; eqMid_ = mid; eqHi_ = hi; eqMf_ = mf;
            }
            for (int i = 0; i < n; ++i) {
                L[i] = highL_.process(midL_.process(lowL_.process(L[i])));
                R[i] = highR_.process(midR_.process(lowR_.process(R[i])));
            }
        }
        const LayerParam types[3] = { Fx1Type, Fx2Type, Fx3Type };
        for (int k = 0; k < 3; ++k) {
            const int b = types[k];
            slots_[size_t(k)].process(dsp::FxType(s.i(LayerParam(b))), L, R, n, s.v[b + 1] * 0.01f, s.v[b + 2] * 0.01f,
                                      s.v[b + 3] * 0.01f, s.v[b + 4] * 0.01f, tempo);
        }
    }

private:
    struct Bq : dsp::Biquad {
        Bq withState(const Bq& other) const noexcept { Bq b = *this; b.z1 = other.z1; b.z2 = other.z2; return b; }
    };
    float sr_ = 48000.f;
    std::array<dsp::EffectSlot, 3> slots_;
    Bq lowL_, lowR_, midL_, midR_, highL_, highR_;
    float eqLo_ = 99.f, eqMid_ = 99.f, eqHi_ = 99.f, eqMf_ = 0.f;
};

Layer::Layer() : fx_(new LayerEffects()) {}
Layer::~Layer() { delete fx_; }

void Layer::prepare(float sampleRate, int maxBlock, int layerIndex) {
    sr_ = sampleRate;
    index_ = layerIndex;
    for (int v = 0; v < kMaxVoices; ++v) { voices_[size_t(v)].prepare(sampleRate, uint32_t(1 + layerIndex * 977 + v * 7919)); voices_[size_t(v)].setSlot(v); }
    fx_->prepare(sampleRate, maxBlock);
    gainL_.prepare(sampleRate, 20.f);
    gainR_.prepare(sampleRate, 20.f);
    reset();
}

void Layer::reset() noexcept {
    for (auto& v : voices_) v.kill();
    fx_->reset();
    stackSize_ = 0;
    perf_ = {};
}

void Layer::setSources(SourceSet* s) noexcept { for (auto& v : voices_) v.setSources(s); }

bool Layer::accepts(int channel, int note, int velocity, const LayerSnapshot& s) const noexcept {
    if (!s.on(On)) return false;
    const int ch = s.i(MidiCh);
    if (ch != 0 && ch != channel) return false;
    if (note < s.i(KeyLo) || note > s.i(KeyHi)) return false;
    return velocity >= s.i(VelLo) && velocity <= s.i(VelHi);
}

void Layer::noteOn(int note, float velocity, const LayerSnapshot& s) noexcept {
    const int mode = s.i(PolyMode);
    const float glideFrom = lastNote_;
    lastNote_ = float(note);
    if (mode != 0) {   // mono / legato: one voice, note stack for last-note priority
        if (stackSize_ < int(stack_.size())) stack_[size_t(stackSize_++)] = note;
        Voice& v = voices_[0];
        if (v.active() && v.held() && mode == 2) { v.legatoTo(note, s); return; }
        v.setAge(++counter_);
        v.start(note, velocity, glideFrom, s, true);
        return;
    }
    // poly: respect the layer's voice limit; steal the oldest released voice, else the oldest held one
    const int limit = std::clamp(s.i(Voices), 1, kMaxVoices);
    int playing = 0;
    for (auto& v : voices_) playing += v.active() ? 1 : 0;
    Voice* target = nullptr;
    // same note re-struck while still sounding: reuse that voice (like a real instrument)
    for (auto& v : voices_) if (v.active() && v.note() == note && !v.held()) { target = &v; break; }
    if (!target && playing < limit) for (auto& v : voices_) if (!v.active()) { target = &v; break; }
    if (!target) {
        Voice* oldestRel = nullptr; Voice* oldest = nullptr;
        for (auto& v : voices_) {
            if (!v.active()) continue;
            if (v.releasing() && (!oldestRel || v.age() < oldestRel->age())) oldestRel = &v;
            if (!oldest || v.age() < oldest->age()) oldest = &v;
        }
        target = oldestRel ? oldestRel : oldest;
    }
    if (!target) return;
    target->setAge(++counter_);
    target->start(note, velocity, glideFrom, s, true);
}

void Layer::noteOff(int note, const LayerSnapshot& s) noexcept {
    const int mode = s.i(PolyMode);
    if (mode != 0) {
        int w = 0;
        for (int r = 0; r < stackSize_; ++r) if (stack_[size_t(r)] != note) stack_[size_t(w++)] = stack_[size_t(r)];
        stackSize_ = w;
        Voice& v = voices_[0];
        if (v.note() != note) return;
        if (stackSize_ > 0) {   // fall back to the previous held note
            const int prev = stack_[size_t(stackSize_ - 1)];
            lastNote_ = float(prev);
            if (mode == 2) v.legatoTo(prev, s); else v.start(prev, 0.8f, float(note), s, true);
            return;
        }
        if (perf_.sustain) v.setHeld(false); else v.release();
        return;
    }
    for (auto& v : voices_)
        if (v.active() && v.held() && v.note() == note) {
            if (perf_.sustain) v.setHeld(false);   // keeps sounding until the pedal is released
            else v.release();
        }
}

void Layer::setSustain(bool on, const LayerSnapshot&) noexcept {
    perf_.sustain = on;
    if (!on)
        for (auto& v : voices_)
            if (v.active() && !v.held() && !v.releasing()) v.release();
}

void Layer::allNotesOff() noexcept {
    for (auto& v : voices_) if (v.active()) v.release();
    stackSize_ = 0;
    perf_.sustain = false;
}

int Layer::activeVoices() const noexcept {
    int n = 0;
    for (const auto& v : voices_) n += v.active() ? 1 : 0;
    return n;
}

void Layer::render(float* L, float* R, int n, const LayerSnapshot& s, double tempo) noexcept {
    std::fill(L, L + n, 0.f);
    std::fill(R, R + n, 0.f);
    for (auto& v : voices_)
        if (v.active()) v.render(L, R, n, s, perf_);
    fx_->process(L, R, n, s, tempo);
    // volume and constant-power pan, smoothed
    const float g = s.on(On) ? dsp::dbToGain(s[Volume]) : 0.f;
    const float pan = s[Pan] * 0.01f;
    const float tl = g * std::sqrt(0.5f * (1.f - pan)) * 1.414f, tr = g * std::sqrt(0.5f * (1.f + pan)) * 1.414f;
    for (int i = 0; i < n; ++i) {
        L[i] *= gainL_.process(tl);
        R[i] *= gainR_.process(tr);
    }
}

} // namespace blenda::engine

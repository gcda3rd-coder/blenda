// SPDX-License-Identifier: AGPL-3.0-or-later
// Blenda - Copyright (C) 2026 the Blenda authors (see AUTHORS).
// Free software under the GNU Affero General Public License v3 or later; see LICENSE.
#include "blenda/engine/Voice.h"

#include "blenda/engine/Sources.h"

namespace blenda::engine {

using namespace params;
using dsp::Wave;

void Voice::prepare(float sampleRate, uint32_t seed) noexcept {
    sr_ = sampleRate;
    rng_ = dsp::Random(seed);
    amp_.prepare(sampleRate);
    filt_.prepare(sampleRate);
    kill();
}

void Voice::kill() noexcept {
    amp_.kill();
    filt_.kill();
    ladderL_.reset(); ladderR_.reset(); svfL_.reset(); svfR_.reset();
    held_ = stealing_ = false;
}

void Voice::start(int note, float velocity, float glideFromNote, const LayerSnapshot& s, bool retrigger) noexcept {
    const bool wasActive = amp_.active() && !stealing_;
    note_ = note;
    velocity_ = velocity;
    notePitch_ = float(note);
    glideFrom_ = glideFromNote;
    glidePos_ = s[Glide] > 0.5f && glideFromNote != float(note) ? 0.f : 1.f;
    engine_ = s.i(Engine);
    unison_ = std::clamp(s.i(Unison), 1, kMaxUnison);
    held_ = true;
    stealing_ = false;
    if (retrigger || !wasActive) {
        // free-running analog oscillators: random start phases, so stacked notes do not phase-cancel
        for (int u = 0; u < kMaxUnison; ++u) {
            o1_[u].reset(rng_.uni());
            o2_[u].reset(rng_.uni());
            driftTarget_[u] = rng_.bi();
            drift_[u] = driftTarget_[u];
        }
        sub_.reset(0.f);
        lfo1_.reset(0.f);
        lfo2_.reset(0.f);
        lfoFade_ = 0.f;
        if (!wasActive) { ladderL_.reset(); ladderR_.reset(); svfL_.reset(); svfR_.reset(); }
    }
    amp_.set(s[AAttack], s[ADecay], s[ASustain] / 100.f, s[ARelease]);
    filt_.set(s[FAttack], s[FDecay], s[FSustain] / 100.f, s[FRelease]);
    if (retrigger || !wasActive) { amp_.gate(true); filt_.gate(true); }
    restruck_ = wasActive;
    if (sources_ && engine_ != 0) sources_->start(*this, engine_, note, velocity, s);
    restruck_ = false;
    controlCountdown_ = 0;
}

void Voice::legatoTo(int note, const LayerSnapshot& s) noexcept {
    glideFrom_ = glidePos_ >= 1.f ? notePitch_ : glideFrom_ + (notePitch_ - glideFrom_) * glidePos_;
    note_ = note;
    notePitch_ = float(note);
    glidePos_ = s[Glide] > 0.5f ? 0.f : 1.f;
    held_ = true;
    if (sources_ && engine_ != 0) sources_->legato(*this, engine_, note, s);
}

void Voice::release() noexcept {
    held_ = false;
    amp_.gate(false);
    filt_.gate(false);
    if (sources_ && engine_ != 0) sources_->release(*this, engine_);
}

void Voice::controlUpdate(const LayerSnapshot& s, const Performance& perf) noexcept {
    const float ci = float(kControlInterval);
    // glide
    if (glidePos_ < 1.f) glidePos_ = std::min(1.f, glidePos_ + ci / (std::max(1.f, s[Glide]) * 0.001f * sr_));
    const float pitchNote = glideFrom_ + (notePitch_ - glideFrom_) * glidePos_;
    // LFO1 (per voice, with fade-in)
    lfoValue_ = lfo1_.advance(dsp::LfoShape(s.i(L1Shape)), s[L1Rate], sr_, kControlInterval, rng_);
    if (lfoFade_ < 1.f) lfoFade_ = s[L1Delay] <= 0.f ? 1.f : std::min(1.f, lfoFade_ + ci / (s[L1Delay] * sr_));
    const float lfo = lfoValue_ * lfoFade_;
    const float vibCents = s[L1Pitch] * lfo + s[ModVib] * perf.modWheel * lfo;
    // LFO2: one free routing (pitch, cutoff, amp, pan, pulse width, engine controls 1-2)
    lfo2Value_ = lfo2_.advance(dsp::LfoShape(s.i(L2Shape)), s[L2Rate], sr_, kControlInterval, rng_);
    const int dest2 = s.i(L2Dest);
    const float m2 = s[L2Amount] * 0.01f * lfo2Value_;
    // pitch in semitones
    const float bend = perf.bend * s[BendRange];
    const float pitch = pitchNote + s[Transpose] + s[Fine] * 0.01f + bend + vibCents * 0.01f + (dest2 == 1 ? m2 * 12.f : 0.f);
    baseHz_ = dsp::noteToHz(pitch);
    // unison detune (with analog drift) and stereo spread: used by every engine
    const float driftAmt = s[Drift] * 0.01f * 0.08f;   // up to +-8 cents of slow drift
    for (int u = 0; u < unison_; ++u) {
        drift_[u] += (driftTarget_[u] - drift_[u]) * 0.002f;
        if (rng_.uni() < 0.002f) driftTarget_[u] = rng_.bi();
        const float spreadPos = unison_ == 1 ? 0.f : (float(u) / float(unison_ - 1)) * 2.f - 1.f;
        const float detCents = spreadPos * s[UniDetune] + drift_[u] * driftAmt * 100.f;
        uniRatio_[u] = dsp::semitonesToRatio(detCents * 0.01f);
        const float pan = spreadPos * s[UniSpread] * 0.01f;
        panL_[u] = std::sqrt(0.5f * (1.f - pan));
        panR_[u] = std::sqrt(0.5f * (1.f + pan));
    }
    // analog oscillators
    if (engine_ == 0) {
        const float o1Ratio = std::exp2(float(s.i(O1Octave)));
        const float o2Ratio = dsp::semitonesToRatio(float(s.i(O2Semi)) + s[O2Fine] * 0.01f);
        for (int u = 0; u < unison_; ++u) {
            dt1_[u] = std::min(0.45f, baseHz_ * o1Ratio * uniRatio_[u] / sr_);
            dt2_[u] = std::min(0.45f, baseHz_ * o1Ratio * o2Ratio * uniRatio_[u] / sr_);
        }
        dtSub_ = std::min(0.45f, baseHz_ * o1Ratio * (s.i(SubOct) == 0 ? 0.5f : 0.25f) / sr_);
        const float pwMod = s[L1Pw] * 0.01f * 0.4f * lfo + (dest2 == 5 ? m2 * 0.45f : 0.f);
        pw1_ = std::clamp(s[O1Pw] * 0.01f + pwMod, 0.05f, 0.95f);
        pw2_ = std::clamp(s[O2Pw] * 0.01f + pwMod, 0.05f, 0.95f);
    }
    // filter cutoff: base * key tracking * envelope * velocity * LFO * wheel * aftertouch (in octaves)
    const float fenv = filt_.value();
    float oct = 0.f;
    oct += (pitchNote - 60.f) / 12.f * s[KeyTrack] * 0.01f;
    oct += s[FEnvAmt] * 0.01f * 6.f * fenv;
    oct += s[VelToCut] * 0.01f * 3.f * (velocity_ - 0.7f);
    oct += s[L1Cutoff] * 0.01f * 3.f * lfo;
    oct += s[ModCut] * 0.01f * 4.f * perf.modWheel;
    oct += s[AtCut] * 0.01f * 4.f * perf.aftertouch;
    if (dest2 == 2) oct += m2 * 4.f;
    const float cutoff = std::clamp(s[Cutoff] * std::exp2(oct), 20.f, 20000.f);
    res_ = s[Reso] * 0.01f;
    drive_ = 1.f + s[FiltDrive] * 0.01f * 4.f;
    const int ft = s.i(FiltType);
    if (ft == 1) g_ = dsp::LadderFilter::coeff(cutoff, sr_);
    else if (ft >= 2) {
        const float q = 0.5f + res_ * res_ * 18.f;
        svfL_.set(cutoff, q, sr_);
        svfR_.set(cutoff, q, sr_);
    }
    // amplitude modulation
    const float trem = 1.f - s[L1Amp] * 0.01f * 0.5f * (1.f - lfo);
    const float at = 1.f + s[AtAmp] * 0.01f * perf.aftertouch * 0.5f;
    ampMod_ = trem * at;
    if (dest2 == 3) ampMod_ *= 1.f - 0.5f * std::fabs(s[L2Amount] * 0.01f) * (1.f - lfo2Value_ * (s[L2Amount] < 0.f ? -1.f : 1.f));
    voicePan_ = dest2 == 4 ? std::clamp(m2, -1.f, 1.f) : 0.f;
    panGL_ = std::sqrt(1.f - voicePan_);
    panGR_ = std::sqrt(1.f + voicePan_);
    // velocity: blend between fixed level and velocity^1.6 (a natural-feeling curve)
    const float vs = s[VelToAmp] * 0.01f;
    velGain_ = (1.f - vs) + vs * std::pow(velocity_, 1.6f);
    if (sources_ && engine_ != 0) {
        if (dest2 == 6 || dest2 == 7) {   // modulate an engine control on a private copy of the snapshot
            modSnap_ = s;
            float& e = modSnap_.v[dest2 == 6 ? E1 : E2];
            e = std::clamp(e + m2 * 50.f, 0.f, 100.f);
            sources_->control(*this, engine_, baseHz_, modSnap_, lfo);
        } else {
            sources_->control(*this, engine_, baseHz_, s, lfo);
        }
    }
}

float Voice::renderAnalog(int u, const LayerSnapshot& s) noexcept {
    bool wrap1 = false, wrap2 = false;
    const Wave w1 = Wave(s.i(O1Wave)), w2 = Wave(s.i(O2Wave));
    const float l1 = s[O1Level] * 0.01f, l2 = s[O2Level] * 0.01f, fm = s[FmAmount] * 0.01f;
    float x2 = 0.f;
    if (l2 > 0.f || fm > 0.f) x2 = o2_[u].process(w2, dt2_[u], pw2_, wrap2);
    // cross-mod: osc2 modulates osc1's frequency (through-zero is avoided by the 0.45 clamp)
    const float dt1 = std::clamp(dt1_[u] * (1.f + fm * 2.f * x2), 0.0001f, 0.45f);
    const float x1 = o1_[u].process(w1, dt1, pw1_, wrap1);
    if (wrap1 && s.on(O2Sync)) o2_[u].sync(o1_[u].phase() / std::max(1e-6f, dt1), dt2_[u]);
    return x1 * l1 + x2 * l2;
}

bool Voice::render(float* L, float* R, int n, const LayerSnapshot& s, const Performance& perf) noexcept {
    if (!amp_.active()) return false;
    const int ft = s.i(FiltType);
    const float subL = s[SubLevel] * 0.01f, noiseL = s[NoiseLevel] * 0.01f;
    const float uniNorm = 1.f / std::sqrt(float(unison_));
    for (int i = 0; i < n; ++i) {
        if (controlCountdown_-- <= 0) {
            controlUpdate(s, perf);
            controlCountdown_ = kControlInterval - 1;
        }
        float xl = 0.f, xr = 0.f;
        if (engine_ == 0) {
            for (int u = 0; u < unison_; ++u) {
                const float x = renderAnalog(u, s);
                xl += x * panL_[u];
                xr += x * panR_[u];
            }
            xl *= uniNorm * 1.414f;
            xr *= uniNorm * 1.414f;
            bool w = false;
            const float extra = (subL > 0.f ? subL * sub_.process(Wave::Sine, dtSub_, 0.5f, w) : 0.f)
                              + (noiseL > 0.f ? noiseL * rng_.bi() * 0.6f : 0.f);
            xl += extra;
            xr += extra;
            xl *= 0.35f;   // headroom: a full saw stack must not clip the filter's drive stage
            xr *= 0.35f;
        } else if (sources_) {
            sources_->render(*this, engine_, xl, xr);
        }
        // filter
        switch (ft) {
        case 1:
            xl = ladderL_.process(xl, g_, res_, drive_);
            xr = ladderR_.process(xr, g_, res_, drive_);
            break;
        case 2: xl = svfL_.process(xl * drive_, dsp::SvfMode::LowPass); xr = svfR_.process(xr * drive_, dsp::SvfMode::LowPass); break;
        case 3: xl = svfL_.process(xl * drive_, dsp::SvfMode::BandPass); xr = svfR_.process(xr * drive_, dsp::SvfMode::BandPass); break;
        case 4: xl = svfL_.process(xl * drive_, dsp::SvfMode::HighPass); xr = svfR_.process(xr * drive_, dsp::SvfMode::HighPass); break;
        case 5: xl = svfL_.process(xl * drive_, dsp::SvfMode::Notch); xr = svfR_.process(xr * drive_, dsp::SvfMode::Notch); break;
        default: break;
        }
        filt_.process();
        const float a = amp_.process() * ampMod_ * velGain_;
        L[i] += xl * a * panGL_;
        R[i] += xr * a * panGR_;
        if (!amp_.active()) {
            if (sources_ && engine_ != 0) sources_->stop(*this, engine_);
            return false;
        }
    }
    return true;
}

} // namespace blenda::engine

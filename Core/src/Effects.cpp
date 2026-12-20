// SPDX-License-Identifier: AGPL-3.0-or-later
// Blenda - Copyright (C) 2026 the Blenda authors (see AUTHORS).
// Free software under the GNU Affero General Public License v3 or later; see LICENSE.
#include "blenda/dsp/Effects.h"

namespace blenda::dsp {

// ------------------------------------------------------------------ reverb
void Reverb::prepare(float sr) {
    sr_ = sr;
    static const float ms[kLines] = { 29.7f, 37.1f, 41.1f, 43.7f, 53.3f, 59.9f, 67.7f, 73.1f };
    for (int i = 0; i < kLines; ++i) {
        base_[size_t(i)] = ms[i] * 0.001f * sr;
        lines_[size_t(i)].prepare(int(base_[size_t(i)] * 2.6f) + 64);
    }
    static const float dms[4] = { 4.7f, 3.6f, 12.7f, 9.3f };
    for (int i = 0; i < 4; ++i) diff_[size_t(i)].prepare(int(dms[i] * 0.001f * sr) + 4);
    preL_.prepare(int(0.25f * sr));
    preR_.prepare(int(0.25f * sr));
    reset();
}

void Reverb::reset() noexcept {
    for (auto& l : lines_) l.reset();
    for (auto& d : diff_) d.reset();
    preL_.reset(); preR_.reset();
    lp_.fill(0.f);
}

void Reverb::process(const float* inL, const float* inR, float* outL, float* outR, int n, float size, float damping,
                     float predelaySec) noexcept {
    const float scale = 0.45f + size * 2.1f;                    // line length scale (room .. hall)
    const float rt60 = 0.4f + size * size * 7.f;                 // seconds
    const float damp = 0.05f + damping * 0.8f;
    const float pre = std::clamp(predelaySec * sr_, 0.f, float(preL_.capacity() - 2));
    static const float dms[4] = { 4.7f, 3.6f, 12.7f, 9.3f };
    for (int i = 0; i < n; ++i) {
        preL_.push(inL[i]);
        preR_.push(inR[i]);
        float a = preL_.read(pre), b = preR_.read(pre);
        // input diffusion (two all-passes per channel)
        for (int k = 0; k < 2; ++k) {
            const float dA = dms[k] * 0.001f * sr_, dB = dms[k + 2] * 0.001f * sr_;
            const float ta = diff_[size_t(k)].read(dA), tb = diff_[size_t(k + 2)].read(dB);
            const float va = a + 0.6f * ta, vb = b + 0.6f * tb;
            diff_[size_t(k)].push(va);
            diff_[size_t(k + 2)].push(vb);
            a = ta - 0.6f * va;
            b = tb - 0.6f * vb;
        }
        modPhase_ += 0.7f / sr_;
        if (modPhase_ >= 1.f) modPhase_ -= 1.f;
        float o[kLines];
        float sum = 0.f;
        for (int k = 0; k < kLines; ++k) {
            const float mod = (k & 1 ? 1.f : -1.f) * 6.f * std::sin(kTwoPi * (modPhase_ + 0.125f * float(k)));
            const float len = base_[size_t(k)] * scale + mod;
            float y = lines_[size_t(k)].read(len);
            const float g = std::pow(10.f, -3.f * len / (rt60 * sr_));
            lp_[size_t(k)] += (y - lp_[size_t(k)]) * (1.f - damp);
            o[k] = lp_[size_t(k)] * g;
            sum += o[k];
        }
        sum *= 2.f / float(kLines);   // Householder: y = x - 2/N * sum
        for (int k = 0; k < kLines; ++k) {
            const float in = (k & 1 ? b : a) * 0.5f;
            lines_[size_t(k)].push(o[k] - sum + in);
        }
        outL[i] = (o[0] + o[2] + o[4] + o[6]) * 0.5f;
        outR[i] = (o[1] + o[3] + o[5] + o[7]) * 0.5f;
    }
}

// ------------------------------------------------------------------ delay
void StereoDelay::prepare(float sr, float maxSeconds) {
    sr_ = sr;
    l_.prepare(int(maxSeconds * sr) + 8);
    r_.prepare(int(maxSeconds * sr) + 8);
    time_.prepare(sr, 80.f);
    reset();
}

void StereoDelay::reset() noexcept { l_.reset(); r_.reset(); lpL_ = lpR_ = hpL_ = hpR_ = 0.f; time_.reset(0.f); }

void StereoDelay::process(const float* inL, const float* inR, float* outL, float* outR, int n, float seconds,
                          float feedback, float tone, bool pingPong) noexcept {
    const float target = std::clamp(seconds * sr_, 1.f, float(l_.capacity() - 4));
    if (time_.y <= 0.f) time_.reset(target);
    const float lpc = 0.05f + tone * 0.9f;   // feedback darkens toward low tone
    for (int i = 0; i < n; ++i) {
        const float d = time_.process(target);
        float yl = l_.readCubic(d), yr = r_.readCubic(d);
        lpL_ += (yl - lpL_) * lpc; lpR_ += (yr - lpR_) * lpc;
        hpL_ += (lpL_ - hpL_) * 0.005f; hpR_ += (lpR_ - hpR_) * 0.005f;   // remove sub build-up
        const float fl = softClip((lpL_ - hpL_) * feedback), fr = softClip((lpR_ - hpR_) * feedback);
        if (pingPong) { l_.push(inL[i] * 0.7f + inR[i] * 0.3f + fr); r_.push(fl); }
        else { l_.push(inL[i] + fl); r_.push(inR[i] + fr); }
        outL[i] = yl;
        outR[i] = yr;
    }
}

// ------------------------------------------------------------------ effect slot
void EffectSlot::prepare(float sr) {
    sr_ = sr;
    dl_.prepare(int(0.05f * sr));
    dr_.prepare(int(0.05f * sr));
    reverb_.prepare(sr);
    delay_.prepare(sr, 2.5f);
    reset();
}

void EffectSlot::reset() noexcept {
    dl_.reset(); dr_.reset(); reverb_.reset(); delay_.reset();
    apL_.fill(0.f); apR_.fill(0.f);
    phase_ = phase2_ = fbL_ = fbR_ = env_ = holdL_ = holdR_ = holdCount_ = lpL_ = lpR_ = 0.f;
    svf_ = {};
}

void EffectSlot::setType(FxType t) noexcept {
    if (t != current_) { reset(); current_ = t; }
}

namespace {
float syncedSeconds(float p2, double tempo) {
    // p2 picks a note value: 1/32 .. 1/1 (12 steps, including dotted and triplet)
    static const float beats[] = { 0.125f, 1.f / 6.f, 0.25f, 0.375f, 1.f / 3.f, 0.5f, 0.75f, 2.f / 3.f, 1.f, 1.5f, 2.f, 4.f };
    const int i = std::clamp(int(p2 * 11.99f), 0, 11);
    return float(60.0 / std::max(20.0, tempo)) * beats[i];
}
} // namespace

void EffectSlot::process(FxType t, float* L, float* R, int n, float p1, float p2, float p3, float mix, double tempo) noexcept {
    setType(t);
    if (t == FxType::Off || mix <= 0.f) return;
    for (int start = 0; start < n; start += int(scratchL_.size())) {
        const int m = std::min(int(scratchL_.size()), n - start);
        float* l = L + start;
        float* r = R + start;
        float* wl = scratchL_.data();
        float* wr = scratchR_.data();
        switch (t) {
        case FxType::Chorus:
        case FxType::Ensemble:
        case FxType::Flanger: {
            const bool ens = t == FxType::Ensemble, fl = t == FxType::Flanger;
            const float rate = fl ? 0.05f + p2 * 2.f : ens ? 0.4f + p2 * 4.f : 0.1f + p2 * 3.f;
            const float depthMs = fl ? 0.3f + p1 * 4.f : ens ? 0.5f + p1 * 3.f : 1.f + p1 * 8.f;
            const float centreMs = fl ? 1.f + depthMs : ens ? 8.f : 10.f;
            const float fb = fl ? (p3 - 0.5f) * 1.8f : 0.f;
            for (int i = 0; i < m; ++i) {
                phase_ += rate / sr_;
                if (phase_ >= 1.f) phase_ -= 1.f;
                phase2_ += rate * 6.3f / sr_;   // ensemble's fast component
                if (phase2_ >= 1.f) phase2_ -= 1.f;
                float ml = std::sin(kTwoPi * phase_), mr = std::sin(kTwoPi * (phase_ + 0.25f));
                if (ens) {
                    ml = (ml + 0.35f * std::sin(kTwoPi * phase2_)) * 0.75f;
                    mr = (std::sin(kTwoPi * (phase_ + 0.333f)) + 0.35f * std::sin(kTwoPi * (phase2_ + 0.5f))) * 0.75f;
                }
                dl_.push(l[i] + fbL_ * fb);
                dr_.push(r[i] + fbR_ * fb);
                const float dL = (centreMs + depthMs * ml) * 0.001f * sr_, dR = (centreMs + depthMs * mr) * 0.001f * sr_;
                wl[i] = dl_.readCubic(dL);
                wr[i] = dr_.readCubic(dR);
                if (ens) { const float c = dl_.readCubic((centreMs + depthMs * std::sin(kTwoPi * (phase_ + 0.666f))) * 0.001f * sr_);
                           wl[i] = 0.6f * wl[i] + 0.4f * c; wr[i] = 0.6f * wr[i] + 0.4f * c; }
                fbL_ = wl[i]; fbR_ = wr[i];
            }
            break;
        }
        case FxType::Phaser: {
            const float rate = 0.05f + p2 * 4.f, fb = p3 * 0.85f;
            for (int i = 0; i < m; ++i) {
                phase_ += rate / sr_;
                if (phase_ >= 1.f) phase_ -= 1.f;
                const float sweep = 0.5f + 0.5f * std::sin(kTwoPi * phase_) * p1;
                const float f = 200.f * std::pow(20.f, sweep);   // 200 Hz .. 4 kHz
                const float tn = std::tan(kPi * f / sr_), a = (tn - 1.f) / (tn + 1.f);
                float xl = l[i] + fbL_ * fb, xr = r[i] + fbR_ * fb;
                for (int s = 0; s < 6; ++s) {
                    const float yl = a * xl + apL_[size_t(s)];
                    apL_[size_t(s)] = xl - a * yl;
                    xl = yl;
                    const float yr = a * xr + apR_[size_t(s)];
                    apR_[size_t(s)] = xr - a * yr;
                    xr = yr;
                }
                fbL_ = xl; fbR_ = xr;
                wl[i] = xl; wr[i] = xr;
            }
            break;
        }
        case FxType::Drive: {
            const float g = 1.f + p1 * p1 * 30.f, out = 1.f / std::sqrt(g) * 1.2f;
            const float c = 0.05f + p3 * 0.9f;
            for (int i = 0; i < m; ++i) {
                float xl = softClip(l[i] * g + p2 * 0.3f) - softClip(p2 * 0.3f);   // p2 = asymmetry (even harmonics)
                float xr = softClip(r[i] * g + p2 * 0.3f) - softClip(p2 * 0.3f);
                lpL_ += (xl - lpL_) * c; lpR_ += (xr - lpR_) * c;
                wl[i] = lpL_ * out; wr[i] = lpR_ * out;
            }
            break;
        }
        case FxType::Compressor: {
            // p1 amount (threshold + ratio), p2 speed, p3 = output trim around auto make-up
            const float thr = -6.f - p1 * 30.f, ratio = 2.f + p1 * 8.f;
            const float att = std::exp(-1.f / ((0.0005f + (1.f - p2) * 0.03f) * sr_));
            const float rel = std::exp(-1.f / ((0.04f + (1.f - p2) * 0.4f) * sr_));
            const float makeup = dbToGain(-thr * (1.f - 1.f / ratio) * 0.5f + (p3 - 0.5f) * 12.f);
            for (int i = 0; i < m; ++i) {
                const float lvl = std::max(std::fabs(l[i]), std::fabs(r[i]));
                env_ = lvl > env_ ? lvl + (env_ - lvl) * att : lvl + (env_ - lvl) * rel;
                const float over = gainToDb(env_) - thr;
                const float gr = over > 0.f ? -over * (1.f - 1.f / ratio) : 0.f;
                const float gg = dbToGain(gr) * makeup;
                wl[i] = l[i] * gg; wr[i] = r[i] * gg;
            }
            break;
        }
        case FxType::Delay: {
            delay_.process(l, r, wl, wr, m, syncedSeconds(p2, tempo), p1 * 0.9f, p3, true);
            break;
        }
        case FxType::Reverb: {
            reverb_.process(l, r, wl, wr, m, p1, 1.f - p3, p2 * 0.1f);
            break;
        }
        case FxType::Rotary: {
            // horn (highs) and drum (lows) with Doppler and amplitude modulation; p1 = speed (slow..fast)
            const float hornHz = 0.8f + p1 * 6.f, drumHz = 0.6f + p1 * 5.f;
            const float split = 800.f / sr_ * kTwoPi;
            for (int i = 0; i < m; ++i) {
                phase_ += hornHz / sr_; if (phase_ >= 1.f) phase_ -= 1.f;
                phase2_ += drumHz / sr_; if (phase2_ >= 1.f) phase2_ -= 1.f;
                const float mono = 0.5f * (l[i] + r[i]);
                lpL_ += (mono - lpL_) * split;
                const float lo = lpL_, hi = mono - lo;
                const float hs = std::sin(kTwoPi * phase_), ds = std::sin(kTwoPi * phase2_);
                dl_.push(hi);
                const float hd = dl_.readCubic((1.5f + 1.2f * hs) * 0.001f * sr_);
                const float bal = 0.3f + p3 * 0.7f;
                wl[i] = hd * (1.f + 0.6f * hs) * bal + lo * (1.f + 0.3f * ds) * (1.f - bal * 0.5f);
                wr[i] = hd * (1.f - 0.6f * hs) * bal + lo * (1.f - 0.3f * ds) * (1.f - bal * 0.5f);
            }
            break;
        }
        case FxType::Tremolo:
        case FxType::AutoPan: {
            const float rate = 0.1f + p2 * p2 * 15.f;
            for (int i = 0; i < m; ++i) {
                phase_ += rate / sr_;
                if (phase_ >= 1.f) phase_ -= 1.f;
                const float sine = std::sin(kTwoPi * phase_);
                const float sq = sine > 0.f ? 1.f : -1.f;
                const float lfo = sine + (sq - sine) * p3;   // p3 = shape: smooth .. square
                if (t == FxType::Tremolo) { const float g = 1.f - p1 * 0.5f * (1.f - lfo); wl[i] = l[i] * g; wr[i] = r[i] * g; }
                else { const float pan = lfo * p1; wl[i] = l[i] * std::sqrt(0.5f * (1.f - pan)) * 1.414f;
                       wr[i] = r[i] * std::sqrt(0.5f * (1.f + pan)) * 1.414f; }
            }
            break;
        }
        case FxType::Bitcrush: {
            const float levels = std::exp2(16.f - p1 * 13.f);       // 16 .. 3 bits
            const float hold = 1.f + p2 * p2 * 40.f;                 // sample-rate reduction
            const float c = 0.05f + p3 * 0.9f;
            for (int i = 0; i < m; ++i) {
                holdCount_ += 1.f;
                if (holdCount_ >= hold) { holdCount_ -= hold; holdL_ = std::round(l[i] * levels) / levels; holdR_ = std::round(r[i] * levels) / levels; }
                lpL_ += (holdL_ - lpL_) * c; lpR_ += (holdR_ - lpR_) * c;
                wl[i] = lpL_; wr[i] = lpR_;
            }
            break;
        }
        case FxType::Filter: {
            // resonant low-pass sweep: p1 cutoff, p2 LFO rate (0 = static), p3 resonance
            const float rate = p2 < 0.02f ? 0.f : 0.05f + p2 * 8.f;
            const float q = 0.7f + p3 * 10.f, k = 1.f / q;
            for (int i = 0; i < m; ++i) {
                phase_ += rate / sr_;
                if (phase_ >= 1.f) phase_ -= 1.f;
                const float sweep = rate > 0.f ? p1 * (0.5f + 0.5f * std::sin(kTwoPi * phase_)) : p1;
                const float g = std::tan(kPi * std::min(0.45f * sr_, 40.f * std::pow(400.f, sweep)) / sr_);
                const float a1 = 1.f / (1.f + g * (g + k)), a2 = g * a1, a3 = g * a2;
                auto run = [&](float x, float& ic1, float& ic2) {
                    const float v3 = x - ic2, v1 = a1 * ic1 + a2 * v3, v2 = ic2 + a2 * ic1 + a3 * v3;
                    ic1 = 2.f * v1 - ic1; ic2 = 2.f * v2 - ic2;
                    return v2;
                };
                wl[i] = run(l[i], svf_.ic1L, svf_.ic2L);
                wr[i] = run(r[i], svf_.ic1R, svf_.ic2R);
            }
            break;
        }
        case FxType::Off:
        case FxType::Count:
            return;
        }
        // equal-power wet/dry
        const float wet = std::sin(mix * kPi * 0.5f), dry = std::cos(mix * kPi * 0.5f);
        const bool insert = t == FxType::Drive || t == FxType::Compressor || t == FxType::Tremolo || t == FxType::AutoPan
                         || t == FxType::Bitcrush || t == FxType::Filter || t == FxType::Rotary || t == FxType::Phaser;
        for (int i = 0; i < m; ++i) {
            if (insert) { l[i] += (wl[i] - l[i]) * mix; r[i] += (wr[i] - r[i]) * mix; }   // crossfade for inserts
            else { l[i] = l[i] * dry + wl[i] * wet; r[i] = r[i] * dry + wr[i] * wet; }
        }
    }
}

} // namespace blenda::dsp

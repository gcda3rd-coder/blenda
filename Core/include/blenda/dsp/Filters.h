// SPDX-License-Identifier: AGPL-3.0-or-later
// Blenda - Copyright (C) 2026 the Blenda authors (see AUTHORS).
// Free software under the GNU Affero General Public License v3 or later; see LICENSE.
//
// Zero-delay-feedback filters: a 4-pole transistor-ladder low-pass with drive and resonance up to
// self-oscillation, and a state-variable filter (LP / BP / HP / notch, 12 dB/oct).
#pragma once

#include "Math.h"

namespace blenda::dsp {

class LadderFilter {
public:
    void reset() noexcept { s_[0] = s_[1] = s_[2] = s_[3] = 0.f; }
    // g from cutoff: computed once per block for speed.
    static float coeff(float cutoffHz, float sampleRate) noexcept {
        const float fc = std::clamp(cutoffHz, 10.f, sampleRate * 0.45f);
        return std::tan(kPi * fc / sampleRate);
    }
    // res 0..1 (1 = self-oscillation), drive >= 1.
    float process(float x, float g, float res, float drive) noexcept {
        const float k = res * 4.2f;
        const float G = g / (1.f + g);
        // estimate the feedback from the stage states (Zavalishin's linear ZDF solution)
        const float G2 = G * G, G3 = G2 * G, G4 = G3 * G;
        const float S = (G3 * s_[0] + G2 * s_[1] + G * s_[2] + s_[3]) / (1.f + g);
        float u = (x * drive - k * S) / (1.f + k * G4);
        u = softClip(u);
        float y = u;
        for (int i = 0; i < 4; ++i) {
            const float v = (y - s_[i]) * G;
            y = v + s_[i];
            s_[i] = y + v;
        }
        return y * (1.f + 0.6f * res);   // keeps level when the resonance thins the low end
    }

private:
    float s_[4] = { 0.f, 0.f, 0.f, 0.f };
};

enum class SvfMode : int { LowPass = 0, BandPass, HighPass, Notch };

class Svf {
public:
    void reset() noexcept { ic1_ = ic2_ = 0.f; }
    void set(float cutoffHz, float q, float sampleRate) noexcept {
        g_ = std::tan(kPi * std::clamp(cutoffHz, 10.f, sampleRate * 0.45f) / sampleRate);
        k_ = 1.f / std::max(0.5f, q);
        a1_ = 1.f / (1.f + g_ * (g_ + k_));
        a2_ = g_ * a1_;
        a3_ = g_ * a2_;
    }
    float process(float x, SvfMode m) noexcept {
        const float v3 = x - ic2_;
        const float v1 = a1_ * ic1_ + a2_ * v3;
        const float v2 = ic2_ + a2_ * ic1_ + a3_ * v3;
        ic1_ = 2.f * v1 - ic1_;
        ic2_ = 2.f * v2 - ic2_;
        switch (m) {
        case SvfMode::LowPass: return v2;
        case SvfMode::BandPass: return v1;
        case SvfMode::HighPass: return x - k_ * v1 - v2;
        case SvfMode::Notch: return x - k_ * v1;
        }
        return v2;
    }

private:
    float g_ = 0.f, k_ = 1.f, a1_ = 0.f, a2_ = 0.f, a3_ = 0.f, ic1_ = 0.f, ic2_ = 0.f;
};

} // namespace blenda::dsp

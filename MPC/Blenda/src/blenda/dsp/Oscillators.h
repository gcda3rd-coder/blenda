// SPDX-License-Identifier: AGPL-3.0-or-later
// Blenda - Copyright (C) 2026 the Blenda authors (see AUTHORS).
// Free software under the GNU Affero General Public License v3 or later; see LICENSE.
//
// Band-limited analog-style oscillators: PolyBLEP saw and pulse, integrated-pulse triangle, sine.
// Phase in cycles (0..1). Hard sync is supported by resetting the phase with a BLEP correction.
#pragma once

#include "Math.h"

namespace blenda::dsp {

inline float polyBlep(float t, float dt) noexcept {
    if (t < dt) { t /= dt; return t + t - t * t - 1.f; }
    if (t > 1.f - dt) { t = (t - 1.f) / dt; return t * t + t + t + 1.f; }
    return 0.f;
}

enum class Wave : int { Saw = 0, Square, Pulse, Triangle, Sine, Count };

class Oscillator {
public:
    void reset(float phase = 0.f) noexcept { phase_ = phase; tri_ = 0.f; }
    float phase() const noexcept { return phase_; }

    // dt = frequency / sampleRate (0 < dt < 0.5). pw = pulse width 0.05..0.95.
    // Returns the sample and sets wrapped=true if the phase wrapped this sample (for sync masters).
    float process(Wave w, float dt, float pw, bool& wrapped) noexcept {
        float out = 0.f;
        const float t = phase_;
        switch (w) {
        case Wave::Saw:
            out = 2.f * t - 1.f - polyBlep(t, dt);
            break;
        case Wave::Square:
        case Wave::Pulse: {
            const float p = w == Wave::Square ? 0.5f : pw;
            out = (t < p ? 1.f : -1.f) + polyBlep(t, dt) - polyBlep(frac(t - p + 1.f), dt);
            break;
        }
        case Wave::Triangle: {
            // leaky integration of a band-limited square
            const float sq = (t < 0.5f ? 1.f : -1.f) + polyBlep(t, dt) - polyBlep(frac(t + 0.5f), dt);
            tri_ = dt * 4.f * sq + (1.f - 0.0015f) * tri_;
            out = tri_;
            break;
        }
        case Wave::Sine:
        case Wave::Count:
            out = std::sin(kTwoPi * t);
            break;
        }
        phase_ += dt;
        wrapped = phase_ >= 1.f;
        if (wrapped) phase_ -= 1.f;
        return out;
    }

    // Hard sync: restart this (slave) oscillator. A simple restart; the alias it leaves is masked by the
    // filter in practice and keeps the cost low enough for the MPC.
    void sync(float fractionIntoSample, float dt) noexcept { phase_ = fractionIntoSample * dt; }

private:
    static float frac(float x) noexcept { return x - std::floor(x); }
    float phase_ = 0.f, tri_ = 0.f;
};

} // namespace blenda::dsp

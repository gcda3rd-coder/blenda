// SPDX-License-Identifier: AGPL-3.0-or-later
// Blenda - Copyright (C) 2026 the Blenda authors (see AUTHORS).
// Free software under the GNU Affero General Public License v3 or later; see LICENSE.
#pragma once

#include "Math.h"

namespace blenda::dsp {

enum class LfoShape : int { Sine = 0, Triangle, SawUp, SawDown, Square, SampleHold, Count };

class Lfo {
public:
    void reset(float phase = 0.f) noexcept { phase_ = phase; held_ = 0.f; }
    // Advances by n samples at rate Hz and returns the value at the start of the block (-1..1).
    float advance(LfoShape s, float rateHz, float sampleRate, int n, Random& rng) noexcept {
        const float v = shape(s);
        const float before = phase_;
        phase_ += rateHz * float(n) / sampleRate;
        if (phase_ >= 1.f) { phase_ -= std::floor(phase_); if (s == LfoShape::SampleHold) held_ = rng.bi(); }
        (void)before;
        return v;
    }
    float shape(LfoShape s) const noexcept {
        const float p = phase_;
        switch (s) {
        case LfoShape::Sine: return std::sin(kTwoPi * p);
        case LfoShape::Triangle: return p < 0.5f ? 4.f * p - 1.f : 3.f - 4.f * p;
        case LfoShape::SawUp: return 2.f * p - 1.f;
        case LfoShape::SawDown: return 1.f - 2.f * p;
        case LfoShape::Square: return p < 0.5f ? 1.f : -1.f;
        case LfoShape::SampleHold: case LfoShape::Count: return held_;
        }
        return 0.f;
    }

private:
    float phase_ = 0.f, held_ = 0.f;
};

} // namespace blenda::dsp

// SPDX-License-Identifier: AGPL-3.0-or-later
// Blenda - Copyright (C) 2026 the Blenda authors (see AUTHORS).
// Free software under the GNU Affero General Public License v3 or later; see LICENSE.
#pragma once

#include "Math.h"

#include <vector>

namespace blenda::dsp {

// Power-of-two circular delay line with linear and cubic interpolated reads. Allocates only in prepare().
class DelayLine {
public:
    void prepare(int maxSamples) {
        int n = 1;
        while (n < maxSamples + 4) n <<= 1;
        buf_.assign(size_t(n), 0.f);
        mask_ = n - 1;
        w_ = 0;
    }
    void reset() noexcept { std::fill(buf_.begin(), buf_.end(), 0.f); }
    void push(float x) noexcept { buf_[size_t(w_)] = x; w_ = (w_ + 1) & mask_; }
    float tap(int d) const noexcept { return buf_[size_t((w_ - 1 - d) & mask_)]; }
    float read(float d) const noexcept {   // linear
        const int i = int(d);
        const float f = d - float(i);
        return tap(i) + f * (tap(i + 1) - tap(i));
    }
    float readCubic(float d) const noexcept {
        const int i = int(d);
        const float f = d - float(i);
        const float y0 = tap(i - 1), y1 = tap(i), y2 = tap(i + 1), y3 = tap(i + 2);
        const float c1 = 0.5f * (y2 - y0), c2 = y0 - 2.5f * y1 + 2.f * y2 - 0.5f * y3, c3 = 0.5f * (y3 - y0) + 1.5f * (y1 - y2);
        return ((c3 * f + c2) * f + c1) * f + y1;
    }
    int capacity() const noexcept { return mask_ - 3; }

private:
    std::vector<float> buf_;
    int mask_ = 0, w_ = 0;
};

// RBJ biquad (direct form II transposed).
struct Biquad {
    float b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0, z1 = 0, z2 = 0;
    void reset() noexcept { z1 = z2 = 0.f; }
    float process(float x) noexcept {
        const float y = b0 * x + z1;
        z1 = b1 * x - a1 * y + z2;
        z2 = b2 * x - a2 * y;
        return y;
    }
    void set(float b0n, float b1n, float b2n, float a0, float a1n, float a2n) noexcept {
        b0 = b0n / a0; b1 = b1n / a0; b2 = b2n / a0; a1 = a1n / a0; a2 = a2n / a0;
    }
    void lowShelf(float f, float db, float sr) noexcept { shelf(f, db, sr, true); }
    void highShelf(float f, float db, float sr) noexcept { shelf(f, db, sr, false); }
    void peak(float f, float q, float db, float sr) noexcept {
        const float A = std::pow(10.f, db / 40.f), w = kTwoPi * f / sr, al = std::sin(w) / (2.f * q), c = std::cos(w);
        set(1 + al * A, -2 * c, 1 - al * A, 1 + al / A, -2 * c, 1 - al / A);
    }
    void lowPass(float f, float q, float sr) noexcept {
        const float w = kTwoPi * std::min(f, sr * 0.45f) / sr, al = std::sin(w) / (2.f * q), c = std::cos(w);
        set((1 - c) / 2, 1 - c, (1 - c) / 2, 1 + al, -2 * c, 1 - al);
    }
    void highPass(float f, float q, float sr) noexcept {
        const float w = kTwoPi * std::min(f, sr * 0.45f) / sr, al = std::sin(w) / (2.f * q), c = std::cos(w);
        set((1 + c) / 2, -(1 + c), (1 + c) / 2, 1 + al, -2 * c, 1 - al);
    }

private:
    void shelf(float f, float db, float sr, bool low) noexcept {
        const float A = std::pow(10.f, db / 40.f), w = kTwoPi * f / sr, c = std::cos(w), s = std::sin(w);
        const float al = s / 2.f * std::sqrt(2.f), sq = 2.f * std::sqrt(A) * al;
        if (low) set(A * ((A + 1) - (A - 1) * c + sq), 2 * A * ((A - 1) - (A + 1) * c), A * ((A + 1) - (A - 1) * c - sq),
                     (A + 1) + (A - 1) * c + sq, -2 * ((A - 1) + (A + 1) * c), (A + 1) + (A - 1) * c - sq);
        else set(A * ((A + 1) + (A - 1) * c + sq), -2 * A * ((A - 1) + (A + 1) * c), A * ((A + 1) + (A - 1) * c - sq),
                 (A + 1) - (A - 1) * c + sq, 2 * ((A - 1) - (A + 1) * c), (A + 1) - (A - 1) * c - sq);
    }
};

} // namespace blenda::dsp

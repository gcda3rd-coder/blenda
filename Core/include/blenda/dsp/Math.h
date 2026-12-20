// SPDX-License-Identifier: AGPL-3.0-or-later
// Blenda - Copyright (C) 2026 the Blenda authors (see AUTHORS).
// Free software under the GNU Affero General Public License v3 or later; see LICENSE.
#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace blenda::dsp {

inline constexpr float kPi = 3.14159265358979323846f;
inline constexpr float kTwoPi = 2.f * kPi;

inline float dbToGain(float db) noexcept { return db <= -120.f ? 0.f : std::pow(10.f, db * 0.05f); }
inline float gainToDb(float g) noexcept { return g <= 1e-6f ? -120.f : 20.f * std::log10(g); }
inline float noteToHz(float note) noexcept { return 440.f * std::exp2((note - 69.f) / 12.f); }
inline float semitonesToRatio(float st) noexcept { return std::exp2(st / 12.f); }

// Fast tanh-like soft clip (Pade), accurate enough for saturation, monotonic, |y| < 1.
inline float softClip(float x) noexcept {
    x = std::clamp(x, -3.f, 3.f);
    return x * (27.f + x * x) / (27.f + 9.f * x * x);
}

// Small fast PRNG (xorshift32), one per voice so voices are independent and real-time safe.
struct Random {
    uint32_t s = 0x9E3779B9u;
    explicit Random(uint32_t seed = 1u) noexcept : s(seed ? seed : 1u) {}
    uint32_t next() noexcept { s ^= s << 13; s ^= s >> 17; s ^= s << 5; return s; }
    float uni() noexcept { return float(next() >> 8) * (1.f / 16777216.f); }   // 0..1
    float bi() noexcept { return uni() * 2.f - 1.f; }                          // -1..1
};

// One-pole parameter smoother (per sample).
struct Smoother {
    float y = 0.f, a = 0.f;
    void prepare(float sampleRate, float ms) noexcept { a = std::exp(-1.f / (0.001f * ms * sampleRate)); }
    void reset(float v) noexcept { y = v; }
    float process(float target) noexcept { y = target + a * (y - target); return y; }
};

} // namespace blenda::dsp

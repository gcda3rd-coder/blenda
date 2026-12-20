// SPDX-License-Identifier: AGPL-3.0-or-later
// Blenda - Copyright (C) 2026 the Blenda authors (see AUTHORS).
// Free software under the GNU Affero General Public License v3 or later; see LICENSE.
//
// Stereo effects. Each layer has three effect slots (any type in any slot) plus a 3-band EQ; the master
// section uses the same reverb and delay. Every effect takes amount / rate-time / tone in 0..1 and a mix.
#pragma once

#include "DelayLine.h"

#include <array>

namespace blenda::dsp {

enum class FxType : int { Off = 0, Chorus, Ensemble, Phaser, Flanger, Drive, Compressor, Delay, Reverb, Rotary,
                          Tremolo, AutoPan, Bitcrush, Filter, Count };

// Feedback-delay-network reverb (8 lines, Householder mixing, damped, modulated). Used per layer and master.
class Reverb {
public:
    void prepare(float sr);
    void reset() noexcept;
    // size 0..1 (room..hall), damping 0..1, predelay seconds. Writes wet only.
    void process(const float* inL, const float* inR, float* outL, float* outR, int n, float size, float damping,
                 float predelaySec) noexcept;

private:
    static constexpr int kLines = 8;
    float sr_ = 48000.f;
    std::array<DelayLine, kLines> lines_;
    std::array<float, kLines> lp_ {}, base_ {};
    DelayLine preL_, preR_;
    std::array<DelayLine, 4> diff_;
    float modPhase_ = 0.f;
};

// Tempo-syncable stereo delay with filtered feedback (ping-pong optional).
class StereoDelay {
public:
    void prepare(float sr, float maxSeconds);
    void reset() noexcept;
    void process(const float* inL, const float* inR, float* outL, float* outR, int n, float seconds, float feedback,
                 float tone, bool pingPong) noexcept;

private:
    float sr_ = 48000.f;
    DelayLine l_, r_;
    Smoother time_;
    float lpL_ = 0.f, lpR_ = 0.f, hpL_ = 0.f, hpR_ = 0.f;
};

class EffectSlot {
public:
    void prepare(float sr);
    void reset() noexcept;
    // in-place on L/R. p1 amount, p2 rate/time, p3 tone (0..1). tempo in BPM for timed effects.
    void process(FxType t, float* L, float* R, int n, float p1, float p2, float p3, float mix, double tempo) noexcept;

private:
    void setType(FxType t) noexcept;
    float sr_ = 48000.f;
    FxType current_ = FxType::Off;
    DelayLine dl_, dr_;
    Reverb reverb_;
    StereoDelay delay_;
    std::array<float, 12> apL_ {}, apR_ {};   // phaser all-pass states
    float phase_ = 0.f, phase2_ = 0.f, fbL_ = 0.f, fbR_ = 0.f, env_ = 0.f, holdL_ = 0.f, holdR_ = 0.f, holdCount_ = 0.f;
    float lpL_ = 0.f, lpR_ = 0.f;
    struct SvfPair { float ic1L = 0, ic2L = 0, ic1R = 0, ic2R = 0; } svf_;
    std::array<float, 512> scratchL_ {}, scratchR_ {};
};

} // namespace blenda::dsp

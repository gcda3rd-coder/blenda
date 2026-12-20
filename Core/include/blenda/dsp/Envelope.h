// SPDX-License-Identifier: AGPL-3.0-or-later
// Blenda - Copyright (C) 2026 the Blenda authors (see AUTHORS).
// Free software under the GNU Affero General Public License v3 or later; see LICENSE.
//
// ADSR with analog-style exponential segments. Times in seconds; sustain 0..1.
// The release starts from wherever the envelope is, so early note-offs never click.
#pragma once

#include "Math.h"

namespace blenda::dsp {

class Adsr {
public:
    enum class Stage { Idle, Attack, Decay, Sustain, Release };

    void prepare(float sampleRate) noexcept { sr_ = sampleRate; }
    void set(float a, float d, float s, float r) noexcept {
        // attack charges toward 1.3 (the familiar fast-then-slowing analog curve) and reaches 1.0 in `a`
        attackCoef_ = std::exp(-1.4663f / (std::max(0.0005f, a) * sr_));   // ln(1.3 / 0.3) = 1.4663
        decayCoef_ = coef(d);
        sustain_ = std::clamp(s, 0.f, 1.f);
        releaseCoef_ = coef(r);
    }
    void gate(bool on) noexcept {
        if (on) { stage_ = Stage::Attack; }
        else if (stage_ != Stage::Idle) { stage_ = Stage::Release; }
    }
    void kill() noexcept { stage_ = Stage::Idle; y_ = 0.f; }
    // Quick fade for voice stealing (about 3 ms).
    void fastRelease() noexcept { stage_ = Stage::Release; releaseCoef_ = coef(0.003f); }
    bool active() const noexcept { return stage_ != Stage::Idle; }
    bool releasing() const noexcept { return stage_ == Stage::Release; }
    Stage stage() const noexcept { return stage_; }
    float value() const noexcept { return y_; }

    float process() noexcept {
        switch (stage_) {
        case Stage::Idle: return 0.f;
        case Stage::Attack:
            y_ = 1.3f - (1.3f - y_) * attackCoef_;
            if (y_ >= 1.f) { y_ = 1.f; stage_ = Stage::Decay; }
            break;
        case Stage::Decay:
            y_ = sustain_ + (y_ - sustain_) * decayCoef_;
            if (y_ - sustain_ < 1e-4f) { y_ = sustain_; stage_ = Stage::Sustain; }
            break;
        case Stage::Sustain:
            y_ = sustain_;
            if (sustain_ <= 0.f) { stage_ = Stage::Idle; y_ = 0.f; }
            break;
        case Stage::Release:
            y_ *= releaseCoef_;
            if (y_ < 1e-4f) { y_ = 0.f; stage_ = Stage::Idle; }
            break;
        }
        return y_;
    }

private:
    float coef(float t) const noexcept { return std::exp(-4.6f / (std::max(0.001f, t) * sr_)); }   // -40 dB in t
    float sr_ = 48000.f, attackCoef_ = 0.f, decayCoef_ = 0.f, sustain_ = 1.f, releaseCoef_ = 0.f, y_ = 0.f;
    Stage stage_ = Stage::Idle;
};

} // namespace blenda::dsp

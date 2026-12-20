// SPDX-License-Identifier: AGPL-3.0-or-later
// Blenda - Copyright (C) 2026 the Blenda authors (see AUTHORS).
// Free software under the GNU Affero General Public License v3 or later; see LICENSE.
//
// The non-analog engines (sample, granular, pluck, mallet, FM, organ, choir). One SourceSet per layer;
// it keeps per-voice engine state in fixed arrays indexed by the voice's slot (no allocation while playing).
#pragma once

#include "Snapshot.h"

namespace blenda::engine {

class Voice;

class SourceSet {
public:
    virtual ~SourceSet() = default;
    virtual void start(Voice& v, int engine, int note, float velocity, const LayerSnapshot& s) noexcept = 0;
    virtual void legato(Voice& v, int engine, int note, const LayerSnapshot& s) noexcept = 0;
    virtual void release(Voice& v, int engine) noexcept = 0;
    virtual void stop(Voice& v, int engine) noexcept = 0;
    // control rate: hz = the voice's current pitch, lfo = LFO1 value (-1..1)
    virtual void control(Voice& v, int engine, float hz, const LayerSnapshot& s, float lfo) noexcept = 0;
    virtual void render(Voice& v, int engine, float& outL, float& outR) noexcept = 0;
};

} // namespace blenda::engine

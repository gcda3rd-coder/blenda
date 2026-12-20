// SPDX-License-Identifier: AGPL-3.0-or-later
// Blenda - Copyright (C) 2026 the Blenda authors (see AUTHORS).
// Free software under the GNU Affero General Public License v3 or later; see LICENSE.
//
// A layer's parameter values for one block, read once from the store (with macros applied), so voices
// never touch atomics in their inner loops.
#pragma once

#include "blenda/params/Params.h"

namespace blenda::engine {

struct LayerSnapshot {
    float v[params::kNumLayerParams] = {};
    float operator[](params::LayerParam p) const noexcept { return v[p]; }
    int i(params::LayerParam p) const noexcept { return int(v[p] + 0.5f); }
    bool on(params::LayerParam p) const noexcept { return v[p] > 0.5f; }
};

// Per-layer performance state (MIDI controllers), shared by its voices.
struct Performance {
    float bend = 0.f;        // -1..1
    float modWheel = 0.f;    // 0..1
    float aftertouch = 0.f;  // 0..1 (channel pressure)
    bool sustain = false;
};

} // namespace blenda::engine

// SPDX-License-Identifier: AGPL-3.0-or-later
// Blenda - Copyright (C) 2026 the Blenda authors (see AUTHORS).
// Free software under the GNU Affero General Public License v3 or later; see LICENSE.
//
// An outside instrument (for example a hosted VST3) used as a layer's sound source instead of Blenda's own
// voices. The layer still does everything else: key and velocity zone, MIDI channel, transpose, the
// arpeggiator, and its EQ, effects, volume and pan. All calls come from the audio thread.
#pragma once

namespace blenda::engine {

struct ExternalSource {
    virtual ~ExternalSource() = default;
    virtual void noteOn(int note, float velocity) noexcept = 0;   // velocity 0..1
    virtual void noteOff(int note) noexcept = 0;
    virtual void controller(int cc, float value) noexcept = 0;    // value 0..1 (1 = mod wheel, 64 = sustain)
    virtual void pitchBend(float bend) noexcept = 0;              // -1..1
    virtual void allNotesOff() noexcept = 0;
    // Adds n samples into L and R. Events sent since the last call start at the first sample.
    virtual void render(float* L, float* R, int n) noexcept = 0;
};

} // namespace blenda::engine

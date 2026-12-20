// SPDX-License-Identifier: AGPL-3.0-or-later
// Blenda - Copyright (C) 2026 the Blenda authors (see AUTHORS).
// Free software under the GNU Affero General Public License v3 or later; see LICENSE.
//
// Multisampled instruments for the Sample and Granular engines. Loaded on a non-audio thread, then handed
// to the synth; the audio thread only reads it. Each zone covers a key and velocity range; zones with the
// same ranges are round-robin alternatives.
#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace blenda::engine {

struct SampleZone {
    int root = 60, loKey = 0, hiKey = 127, loVel = 1, hiVel = 127;
    float tuneCents = 0.f, gainDb = 0.f, sampleRate = 48000.f;
    int loopStart = -1, loopEnd = -1;   // sample frames; -1 = one-shot
    std::vector<float> L, R;            // padded: 1 frame before, 3 after (for cubic interpolation)
    int frames() const noexcept { return int(L.size()) - 4; }
    const float* left() const noexcept { return L.data() + 1; }
    const float* right() const noexcept { return R.data() + 1; }
    bool looped() const noexcept { return loopEnd > loopStart && loopStart >= 0; }
};

struct SampleInstrument {
    std::string name, category, credit;   // credit: original source and its licence
    std::vector<SampleZone> zones;
};

class SampleBank {
public:
    int addInstrument(const std::string& name, const std::string& category = {}, const std::string& credit = {});
    // Adds a zone (R empty = mono). Data is copied and padded.
    void addZone(int instrument, SampleZone desc, const std::vector<float>& L, const std::vector<float>& R);
    // Reads a WAV file (PCM 16/24/32 or float 32, mono or stereo, 'smpl' loop if present). Returns false on error.
    static bool readWav(const std::string& path, std::vector<float>& L, std::vector<float>& R, float& sampleRate,
                        int& loopStart, int& loopEnd, std::string* error = nullptr);

    int numInstruments() const noexcept { return int(instruments_.size()); }
    const SampleInstrument& instrument(int i) const noexcept { return instruments_[size_t(i)]; }
    int find(const std::string& name) const noexcept;

    // The zone for this note and velocity (nearest by key if none covers it). rr advances round robins.
    const SampleZone* pick(int instrument, int note, int velocity, uint32_t rr) const noexcept;

private:
    std::vector<SampleInstrument> instruments_;
};

} // namespace blenda::engine

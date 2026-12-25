// SPDX-License-Identifier: AGPL-3.0-or-later
// Blenda - Copyright (C) 2026 the Blenda authors (see AUTHORS).
// Free software under the GNU Affero General Public License v3 or later; see LICENSE.
//
// Multisampled instruments for the Sample and Granular engines.
// A library is a folder of <Category>/<Instrument>.sfz files (standard SFZ, WAV or FLAC audio).
// scanLibrary() indexes it without loading audio; load() reads one instrument on a background thread and
// publishes it when complete. The audio thread only reads instruments that are ready(), so loading never
// disturbs playback. Audio is kept as 16-bit to halve memory.
#pragma once

#include <atomic>
#include <cstdint>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

namespace blenda::engine {

struct SampleZone {
    int root = 60, loKey = 0, hiKey = 127, loVel = 1, hiVel = 127;
    float tuneCents = 0.f, gainDb = 0.f, sampleRate = 48000.f;   // tuneCents: SFZ tune + 100 x transpose = how much higher to play
    int loopStart = -1, loopEnd = -1;   // sample frames (inclusive end); -1 = one-shot
    std::vector<int16_t> L, R;          // padded: 1 frame before, 3 after (for cubic interpolation)
    int frames() const noexcept { return int(L.size()) - 4; }
    const int16_t* left() const noexcept { return L.data() + 1; }
    const int16_t* right() const noexcept { return R.data() + 1; }
    bool looped() const noexcept { return loopEnd > loopStart && loopStart >= 0; }
};

struct SampleInstrument {
    std::string name, category, credit, path;   // path: the .sfz (empty for instruments built in code)
    std::vector<SampleZone> zones;              // read by the audio thread only when ready
    std::atomic<bool> ready { false };
    size_t bytes() const noexcept;
};

class SampleBank {
public:
    SampleBank() = default;
    SampleBank(const SampleBank&) = delete;
    SampleBank& operator=(const SampleBank&) = delete;

    // ---- building (not on the audio thread)
    int addInstrument(const std::string& name, const std::string& category = {}, const std::string& credit = {});
    void addZone(int instrument, SampleZone desc, const std::vector<float>& L, const std::vector<float>& R);
    void markReady(int instrument) noexcept;   // addZone'd instruments: publish
    // Indexes <dir>/<Category>/*.sfz (sorted by category, then name). Returns the number found.
    int scanLibrary(const std::string& dir);
    // Loads one scanned instrument's audio (blocking; call from a loader thread). True if ready.
    bool load(int instrument, std::string* error = nullptr);
    // Unloading, in two steps (frees memory on small devices). beginUnload makes the instrument invisible to
    // new notes; the caller must then make sure no voice can still be reading it (stop the voices and let the
    // audio thread finish a block) before finishUnload releases the audio.
    bool beginUnload(int instrument) noexcept;
    void finishUnload(int instrument);
    // Loads an .sfz file as a new instrument (blocking).
    int loadSfz(const std::string& path, const std::string& name, const std::string& category, std::string* error = nullptr);

    static bool readAudio(const std::string& path, std::vector<float>& L, std::vector<float>& R, float& sampleRate,
                          int& loopStart, int& loopEnd, std::string* error = nullptr);
    static bool readWav(const std::string& path, std::vector<float>& L, std::vector<float>& R, float& sampleRate,
                        int& loopStart, int& loopEnd, std::string* error = nullptr);

    // ---- queries
    int numInstruments() const noexcept { return int(instruments_.size()); }
    const SampleInstrument& instrument(int i) const noexcept { return *instruments_[size_t(i)]; }
    int find(const std::string& name) const noexcept;
    bool ready(int i) const noexcept {
        return i >= 0 && i < numInstruments() && instruments_[size_t(i)]->ready.load(std::memory_order_acquire);
    }

    // Audio thread: the zone for this note and velocity (nearest by key if none covers it), nullptr if the
    // instrument is not loaded. rr advances round robins among zones with identical ranges.
    const SampleZone* pick(int instrument, int note, int velocity, uint32_t rr) const noexcept;

private:
    bool parseSfz(SampleInstrument& inst, std::string* error);
    std::vector<std::unique_ptr<SampleInstrument>> instruments_;
    std::mutex loadMutex_;
};

} // namespace blenda::engine

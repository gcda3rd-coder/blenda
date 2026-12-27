// SPDX-License-Identifier: AGPL-3.0-or-later
// Blenda - Copyright (C) 2026 the Blenda authors (see AUTHORS).
// Free software under the GNU Affero General Public License v3 or later; see LICENSE.
//
// One of the four instrument layers: its voices (poly / mono / legato, with stealing), key and velocity
// zone, MIDI channel, performance controllers, and its own EQ and effects chain (Effects.h).
#pragma once

#include "External.h"
#include "Voice.h"

#include <array>
#include <atomic>

namespace blenda::engine {

class LayerEffects;

// Host transport at the start of a render call (for the arpeggiator's sync).
struct Transport {
    double ppq = 0.0;      // position in quarter notes
    bool playing = false;
};

class Layer {
public:
    static constexpr int kMaxVoices = 32;

    Layer();
    ~Layer();
    void prepare(float sampleRate, int maxBlock, int layerIndex);
    void reset() noexcept;
    void setSources(SourceSet* s) noexcept;

    bool accepts(int channel, int note, int velocity, const LayerSnapshot& s) const noexcept;
    void noteOn(int note, float velocity, const LayerSnapshot& s) noexcept;
    void noteOff(int note, const LayerSnapshot& s) noexcept;
    void allNotesOff() noexcept;
    void killVoices() noexcept;   // silences at once (no release); effects tails keep ringing
    void setSustain(bool on, const LayerSnapshot& s) noexcept;
    Performance& perf() noexcept { return perf_; }

    // Renders this layer (arpeggiator, voices, EQ, effects, volume and pan) into L/R (overwritten), n <= maxBlock.
    void render(float* L, float* R, int n, const LayerSnapshot& s, double tempo, const Transport& tr = {}) noexcept;
    int activeVoices() const noexcept;
    int arpStepPlaying() const noexcept { return arpLastStep_; }   // for the SEQUENCE page; -1 = idle

    // An outside instrument replaces this layer's voices (nullptr = Blenda's own sound). Change it only
    // while audio processing is suspended; the caller keeps the object alive while it is set.
    void setExternal(ExternalSource* e) noexcept;
    ExternalSource* external() const noexcept { return ext_.load(std::memory_order_acquire); }
    // Plugin-host mode: a layer with no outside instrument is silent (Blenda's own voices never play)
    void setExternalOnly(bool b) noexcept { externalOnly_.store(b, std::memory_order_relaxed); }
    // ...unless one of Blenda's own sounds was put in the slot (a sound pack's instrument)
    void setOwnSound(bool b) noexcept { ownSound_.store(b, std::memory_order_relaxed); }
    bool ownSound() const noexcept { return ownSound_.load(std::memory_order_relaxed); }
    void setOwnGain(float g) noexcept { ownGain_.store(g, std::memory_order_relaxed); }   // its share of a blend

private:
    void voiceNoteOn(int note, float velocity, const LayerSnapshot& s) noexcept;
    void voiceNoteOff(int note, const LayerSnapshot& s) noexcept;
    void renderVoices(float* L, float* R, int n, const LayerSnapshot& s) noexcept;
    void arpTrigger(const LayerSnapshot& s) noexcept;
    void arpReleasePlaying(const LayerSnapshot& s) noexcept;
    double arpStepSamples(const LayerSnapshot& s, double tempo, int64_t stepIndex) const noexcept;

    float sr_ = 48000.f;
    int index_ = 0;
    std::array<Voice, kMaxVoices> voices_;
    Performance perf_;
    uint64_t counter_ = 0;
    // mono / legato note stack
    std::array<int, 16> stack_ {};
    int stackSize_ = 0;
    float lastNote_ = 60.f;
    uint64_t clock_ = 0, lastOnClock_ = 0;   // samples rendered; when the last note started (chord detection for glide)
    LayerEffects* fx_ = nullptr;
    // arpeggiator
    struct Held { int note; float vel; uint32_t order; };
    std::array<Held, 32> held_ {};
    int heldCount_ = 0, keysDown_ = 0, arpLastStep_ = -1;
    uint32_t heldOrder_ = 0, arpRng_ = 0x2545F491u;
    bool arpWasOn_ = false;
    double arpToNext_ = 0.0, arpGateLeft_ = -1.0;
    int64_t arpStep_ = 0;
    std::array<int, 32> arpPlaying_ {};
    int arpPlayingCount_ = 0;
    dsp::Smoother gainL_, gainR_;
    std::atomic<ExternalSource*> ext_ { nullptr };
    std::atomic<bool> externalOnly_ { false };
    std::atomic<bool> ownSound_ { false };
    std::atomic<float> ownGain_ { 1.f };
    std::array<int8_t, 128> extNote_ {};     // note sent to the outside instrument for each played key (-1 = none)
    float extBend_ = 0.f, extMod_ = 0.f;
};

} // namespace blenda::engine

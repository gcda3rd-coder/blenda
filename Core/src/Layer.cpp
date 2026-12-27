// SPDX-License-Identifier: AGPL-3.0-or-later
// Blenda - Copyright (C) 2026 the Blenda authors (see AUTHORS).
// Free software under the GNU Affero General Public License v3 or later; see LICENSE.
#include "blenda/engine/Layer.h"

#include "blenda/dsp/Effects.h"

#include <vector>

namespace blenda::engine {

using namespace params;

// The layer's own EQ and three effect slots.
class LayerEffects {
public:
    void prepare(float sr, int maxBlock) {
        sr_ = sr;
        for (auto& s : slots_) s.prepare(sr);
        (void)maxBlock;
        reset();
    }
    void reset() noexcept {
        for (auto& s : slots_) s.reset();
        for (auto* b : { &lowL_, &lowR_, &midL_, &midR_, &highL_, &highR_ }) b->reset();
    }
    void process(float* L, float* R, int n, const LayerSnapshot& s, double tempo) noexcept {
        const float lo = s[EqLow], mid = s[EqMid], hi = s[EqHigh], mf = s[EqMidFreq];
        if (lo != 0.f || mid != 0.f || hi != 0.f) {
            if (lo != eqLo_ || mid != eqMid_ || hi != eqHi_ || mf != eqMf_) {
                lowL_.lowShelf(180.f, lo, sr_); lowR_ = lowL_.withState(lowR_);
                midL_.peak(mf, 0.9f, mid, sr_); midR_ = midL_.withState(midR_);
                highL_.highShelf(5000.f, hi, sr_); highR_ = highL_.withState(highR_);
                eqLo_ = lo; eqMid_ = mid; eqHi_ = hi; eqMf_ = mf;
            }
            for (int i = 0; i < n; ++i) {
                L[i] = highL_.process(midL_.process(lowL_.process(L[i])));
                R[i] = highR_.process(midR_.process(lowR_.process(R[i])));
            }
        }
        const LayerParam types[3] = { Fx1Type, Fx2Type, Fx3Type };
        for (int k = 0; k < 3; ++k) {
            const int b = types[k];
            slots_[size_t(k)].process(dsp::FxType(s.i(LayerParam(b))), L, R, n, s.v[b + 1] * 0.01f, s.v[b + 2] * 0.01f,
                                      s.v[b + 3] * 0.01f, s.v[b + 4] * 0.01f, tempo);
        }
    }

private:
    struct Bq : dsp::Biquad {
        Bq withState(const Bq& other) const noexcept { Bq b = *this; b.z1 = other.z1; b.z2 = other.z2; return b; }
    };
    float sr_ = 48000.f;
    std::array<dsp::EffectSlot, 3> slots_;
    Bq lowL_, lowR_, midL_, midR_, highL_, highR_;
    float eqLo_ = 99.f, eqMid_ = 99.f, eqHi_ = 99.f, eqMf_ = 0.f;
};

Layer::Layer() : fx_(new LayerEffects()) { extNote_.fill(-1); }
Layer::~Layer() { delete fx_; }

void Layer::prepare(float sampleRate, int maxBlock, int layerIndex) {
    sr_ = sampleRate;
    index_ = layerIndex;
    for (int v = 0; v < kMaxVoices; ++v) { voices_[size_t(v)].prepare(sampleRate, uint32_t(1 + layerIndex * 977 + v * 7919)); voices_[size_t(v)].setSlot(v); }
    fx_->prepare(sampleRate, maxBlock);
    gainL_.prepare(sampleRate, 20.f);
    gainR_.prepare(sampleRate, 20.f);
    reset();
}

void Layer::reset() noexcept {
    for (auto& v : voices_) v.kill();
    fx_->reset();
    stackSize_ = 0;
    perf_ = {};
}

void Layer::setSources(SourceSet* s) noexcept { for (auto& v : voices_) v.setSources(s); }

bool Layer::accepts(int channel, int note, int velocity, const LayerSnapshot& s) const noexcept {
    if (!s.on(On)) return false;
    const int ch = s.i(MidiCh);
    if (ch != 0 && ch != channel) return false;
    if (note < s.i(KeyLo) || note > s.i(KeyHi)) return false;
    return velocity >= s.i(VelLo) && velocity <= s.i(VelHi);
}

void Layer::setExternal(ExternalSource* e) noexcept {
    if (auto* old = ext_.load()) old->allNotesOff();
    extNote_.fill(-1);
    extBend_ = extMod_ = 0.f;
    ext_.store(e, std::memory_order_release);
}

void Layer::voiceNoteOn(int note, float velocity, const LayerSnapshot& s) noexcept {
    if (ext_.load(std::memory_order_acquire) == nullptr && externalOnly_.load(std::memory_order_relaxed)
        && !ownSound_.load(std::memory_order_relaxed)) return;   // empty slot
    if (auto* e = ext_.load(std::memory_order_acquire)) {   // outside instrument: transpose, then pass the note on
        const int out = std::clamp(note + int(std::lround(s[Transpose])), 0, 127);
        if (extNote_[size_t(note)] >= 0) e->noteOff(extNote_[size_t(note)]);
        extNote_[size_t(note)] = int8_t(out);
        e->noteOn(out, velocity);
        return;
    }
    const int mode = s.i(PolyMode);
    // Glide only when playing legato: another key is still held, and this note isn't part of a chord struck
    // together (notes within 30 ms). A fresh note never bends in from whatever was played last.
    bool legato = false;
    if (mode != 0) legato = stackSize_ > 0;
    else for (const auto& v : voices_) if (v.active() && v.held() && v.note() != note) { legato = true; break; }
    const bool chord = clock_ - lastOnClock_ < uint64_t(0.03 * double(sr_));
    const float glideFrom = legato && !chord ? lastNote_ : float(note);
    lastNote_ = float(note);
    lastOnClock_ = clock_;
    if (mode != 0) {   // mono / legato: one voice, note stack for last-note priority
        if (stackSize_ < int(stack_.size())) stack_[size_t(stackSize_++)] = note;
        Voice& v = voices_[0];
        if (v.active() && v.held() && mode == 2) { v.legatoTo(note, s); return; }
        v.setAge(++counter_);
        v.start(note, velocity, glideFrom, s, true);
        return;
    }
    // poly: respect the layer's voice limit; steal the oldest released voice, else the oldest held one
    const int limit = std::clamp(s.i(Voices), 1, kMaxVoices);
    int playing = 0;
    for (auto& v : voices_) playing += v.active() ? 1 : 0;
    Voice* target = nullptr;
    // same note re-struck while still sounding: reuse that voice (like a real instrument)
    for (auto& v : voices_) if (v.active() && v.note() == note && !v.held()) { target = &v; break; }
    if (!target && playing < limit) for (auto& v : voices_) if (!v.active()) { target = &v; break; }
    if (!target) {
        Voice* oldestRel = nullptr; Voice* oldest = nullptr;
        for (auto& v : voices_) {
            if (!v.active()) continue;
            if (v.releasing() && (!oldestRel || v.age() < oldestRel->age())) oldestRel = &v;
            if (!oldest || v.age() < oldest->age()) oldest = &v;
        }
        target = oldestRel ? oldestRel : oldest;
    }
    if (!target) return;
    target->setAge(++counter_);
    target->start(note, velocity, glideFrom, s, true);
}

void Layer::voiceNoteOff(int note, const LayerSnapshot& s) noexcept {
    if (auto* e = ext_.load(std::memory_order_acquire)) {
        if (note >= 0 && note < 128 && extNote_[size_t(note)] >= 0) {
            e->noteOff(extNote_[size_t(note)]);
            extNote_[size_t(note)] = -1;
        }
        return;
    }
    const int mode = s.i(PolyMode);
    if (mode != 0) {
        int w = 0;
        for (int r = 0; r < stackSize_; ++r) if (stack_[size_t(r)] != note) stack_[size_t(w++)] = stack_[size_t(r)];
        stackSize_ = w;
        Voice& v = voices_[0];
        if (v.note() != note) return;
        if (stackSize_ > 0) {   // fall back to the previous held note
            const int prev = stack_[size_t(stackSize_ - 1)];
            lastNote_ = float(prev);
            if (mode == 2) v.legatoTo(prev, s); else v.start(prev, 0.8f, float(note), s, true);
            return;
        }
        if (perf_.sustain) v.setHeld(false); else v.release();
        return;
    }
    for (auto& v : voices_)
        if (v.active() && v.held() && v.note() == note) {
            if (perf_.sustain) v.setHeld(false);   // keeps sounding until the pedal is released
            else v.release();
        }
}

// ---------------------------------------------------------------- arpeggiator / step sequencer
void Layer::noteOn(int note, float velocity, const LayerSnapshot& s) noexcept {
    if (!s.on(ArpOn)) { voiceNoteOn(note, velocity, s); return; }
    if (keysDown_ == 0 && s.on(ArpLatch)) heldCount_ = 0;   // latch: a new chord replaces the old one
    ++keysDown_;
    for (int i = 0; i < heldCount_; ++i)
        if (held_[size_t(i)].note == note) { held_[size_t(i)].vel = velocity; return; }
    if (heldCount_ == 0) {   // a new phrase: the pattern starts again from step 1 (free-running: now)
        arpReleasePlaying(s);
        arpToNext_ = 0.0;
        arpStep_ = 0;
    }
    if (heldCount_ < int(held_.size())) held_[size_t(heldCount_++)] = { note, velocity, heldOrder_++ };
}

void Layer::noteOff(int note, const LayerSnapshot& s) noexcept {
    if (!s.on(ArpOn)) { voiceNoteOff(note, s); return; }
    keysDown_ = std::max(0, keysDown_ - 1);
    if (s.on(ArpLatch)) return;
    for (int i = 0; i < heldCount_; ++i)
        if (held_[size_t(i)].note == note) { held_[size_t(i)] = held_[size_t(--heldCount_)]; break; }
}

void Layer::arpReleasePlaying(const LayerSnapshot& s) noexcept {
    for (int i = 0; i < arpPlayingCount_; ++i) voiceNoteOff(arpPlaying_[size_t(i)], s);
    arpPlayingCount_ = 0;
    arpGateLeft_ = -1.0;
}

double Layer::arpStepSamples(const LayerSnapshot& s, double tempo, int64_t stepIndex) const noexcept {
    static const double beats[] = { 0.125, 1.0 / 6.0, 0.25, 0.375, 1.0 / 3.0, 0.5, 0.75, 2.0 / 3.0, 1.0, 1.5, 2.0, 4.0 };
    const double len = beats[std::clamp(s.i(ArpRate), 0, 11)] * 60.0 / std::max(20.0, tempo) * double(sr_);
    const double sw = double(s[ArpSwing]) * 0.01 * 0.5;   // 75% swing: steps of 1.375 and 0.625
    return len * ((stepIndex & 1) == 0 ? 1.0 + sw : 1.0 - sw);
}

void Layer::arpTrigger(const LayerSnapshot& s) noexcept {
    arpReleasePlaying(s);
    const int len = std::clamp(s.i(ArpLength), 1, 16);
    const int stepInPattern = int(arpStep_ % len);
    arpLastStep_ = stepInPattern;
    const int stepVal = s.i(LayerParam(ArpS1 + stepInPattern));
    const int64_t idx = arpStep_++;
    if (heldCount_ == 0 || stepVal == 0) return;
    // the note list: held notes sorted (or as played), repeated over the octave range
    std::array<Held, 32> h {};
    const int n = heldCount_;
    for (int i = 0; i < n; ++i) h[size_t(i)] = held_[size_t(i)];
    const int mode = s.i(ArpMode);
    if (mode == 5) std::sort(h.begin(), h.begin() + n, [](const Held& a, const Held& b) { return a.order < b.order; });
    else std::sort(h.begin(), h.begin() + n, [](const Held& a, const Held& b) { return a.note < b.note; });
    const int oct = std::clamp(s.i(ArpOct), 1, 4);
    const int total = n * oct;
    auto noteAt = [&](int k) { return h[size_t(k % n)].note + 12 * (k / n); };
    auto velAt = [&](int k) { return h[size_t(k % n)].vel; };
    const float accent = stepVal == 2 ? 1.3f : 1.f;
    if (mode == 6) {   // chord: all held notes on every step
        for (int k = 0; k < n && arpPlayingCount_ < int(arpPlaying_.size()); ++k) {
            const int note = std::clamp(h[size_t(k)].note, 0, 127);
            voiceNoteOn(note, std::min(1.f, h[size_t(k)].vel * accent), s);
            arpPlaying_[size_t(arpPlayingCount_++)] = note;
        }
        return;
    }
    int k = 0;
    switch (mode) {
    case 0: case 5: k = int(idx % total); break;
    case 1: k = total - 1 - int(idx % total); break;
    case 2: case 3: {
        const int cycle = std::max(1, 2 * total - 2);
        int p = int(idx % cycle);
        if (total == 1) p = 0;
        int up = p < total ? p : cycle - p;
        k = mode == 2 ? up : total - 1 - up;
        break;
    }
    case 4: {
        arpRng_ ^= arpRng_ << 13; arpRng_ ^= arpRng_ >> 17; arpRng_ ^= arpRng_ << 5;
        k = int(arpRng_ % uint32_t(total));
        break;
    }
    default: break;
    }
    const int note = std::clamp(noteAt(k), 0, 127);
    voiceNoteOn(note, std::min(1.f, velAt(k) * accent), s);
    arpPlaying_[0] = note;
    arpPlayingCount_ = 1;
}

void Layer::setSustain(bool on, const LayerSnapshot&) noexcept {
    perf_.sustain = on;
    if (auto* e = ext_.load(std::memory_order_acquire)) e->controller(64, on ? 1.f : 0.f);
    if (!on)
        for (auto& v : voices_)
            if (v.active() && !v.held() && !v.releasing()) v.release();
}

void Layer::allNotesOff() noexcept {
    if (auto* e = ext_.load(std::memory_order_acquire)) { e->allNotesOff(); extNote_.fill(-1); }
    for (auto& v : voices_) if (v.active()) v.release();
    stackSize_ = 0;
    perf_.sustain = false;
    heldCount_ = keysDown_ = arpPlayingCount_ = 0;
    arpGateLeft_ = -1.0;
    arpLastStep_ = -1;
}

void Layer::killVoices() noexcept {
    if (auto* e = ext_.load(std::memory_order_acquire)) { e->allNotesOff(); extNote_.fill(-1); }
    for (auto& v : voices_) v.kill();
    stackSize_ = heldCount_ = keysDown_ = arpPlayingCount_ = 0;
    arpGateLeft_ = -1.0;
    arpLastStep_ = -1;
    perf_.sustain = false;
}

int Layer::activeVoices() const noexcept {
    int n = 0;
    for (const auto& v : voices_) n += v.active() ? 1 : 0;
    return n;
}

void Layer::renderVoices(float* L, float* R, int n, const LayerSnapshot& s) noexcept {
    if (auto* e = ext_.load(std::memory_order_acquire)) {
        if (perf_.bend != extBend_) { extBend_ = perf_.bend; e->pitchBend(extBend_); }
        if (perf_.modWheel != extMod_) { extMod_ = perf_.modWheel; e->controller(1, extMod_); }
        e->render(L, R, n);
        return;
    }
    if (externalOnly_.load(std::memory_order_relaxed) && !ownSound_.load(std::memory_order_relaxed))
        return;   // plugin-host mode: no plugin, no sound
    for (auto& v : voices_)
        if (v.active()) v.render(L, R, n, s, perf_);
}

void Layer::render(float* L, float* R, int n, const LayerSnapshot& s, double tempo, const Transport& tr) noexcept {
    clock_ += uint64_t(n);
    std::fill(L, L + n, 0.f);
    std::fill(R, R + n, 0.f);
    const bool arp = s.on(ArpOn);
    if (!arp) {
        if (arpWasOn_) { arpReleasePlaying(s); heldCount_ = keysDown_ = 0; arpLastStep_ = -1; }
        arpWasOn_ = false;
        renderVoices(L, R, n, s);
    } else {
        arpWasOn_ = true;
        if (tr.playing) {   // follow the host: step boundaries on the song's grid
            static const double beats[] = { 0.125, 1.0 / 6.0, 0.25, 0.375, 1.0 / 3.0, 0.5, 0.75, 2.0 / 3.0, 1.0, 1.5, 2.0, 4.0 };
            const double stepBeats = beats[std::clamp(s.i(ArpRate), 0, 11)];
            const double sw = double(s[ArpSwing]) * 0.01 * 0.5;
            const double pair = 2.0 * stepBeats, first = stepBeats * (1.0 + sw);
            const double ppq = std::max(0.0, tr.ppq);
            const double pairs = std::floor(ppq / pair), inPair = ppq - pairs * pair;
            const double toNextBeats = inPair < 1e-9 ? 0.0 : inPair < first ? first - inPair : pair - inPair;
            arpToNext_ = toNextBeats * 60.0 / std::max(20.0, tempo) * double(sr_);
            arpStep_ = int64_t(pairs) * 2 + (inPair < 1e-9 ? 0 : inPair < first ? 1 : 2);
        }
        int done = 0;
        while (done < n) {
            double next = double(n - done);
            if (arpToNext_ < next) next = std::max(0.0, arpToNext_);
            if (arpGateLeft_ >= 0.0 && arpGateLeft_ < next) next = arpGateLeft_;
            const int chunk = std::min(n - done, int(std::ceil(next)));
            if (chunk > 0) {
                renderVoices(L + done, R + done, chunk, s);
                done += chunk;
                arpToNext_ -= chunk;
                if (arpGateLeft_ >= 0.0) arpGateLeft_ -= chunk;
            }
            if (arpGateLeft_ >= 0.0 && arpGateLeft_ <= 0.0) arpReleasePlaying(s);
            if (arpToNext_ <= 0.0) {
                const int64_t stepNow = arpStep_;
                const double len = arpStepSamples(s, tempo, stepNow);
                arpTrigger(s);
                arpToNext_ += len;
                if (arpPlayingCount_ > 0) arpGateLeft_ = std::max(0.005 * double(sr_), len * double(s[ArpGate]) * 0.01);
                if (heldCount_ == 0) arpLastStep_ = -1;
            }
        }
    }
    fx_->process(L, R, n, s, tempo);
    // volume and constant-power pan, smoothed
    const float g = (s.on(On) ? dsp::dbToGain(s[Volume]) : 0.f)
                  * (ownSound_.load(std::memory_order_relaxed) ? ownGain_.load(std::memory_order_relaxed) : 1.f);
    const float pan = s[Pan] * 0.01f;
    const float tl = g * std::sqrt(0.5f * (1.f - pan)) * 1.414f, trg = g * std::sqrt(0.5f * (1.f + pan)) * 1.414f;
    for (int i = 0; i < n; ++i) {
        L[i] *= gainL_.process(tl);
        R[i] *= gainR_.process(trg);
    }
}

} // namespace blenda::engine

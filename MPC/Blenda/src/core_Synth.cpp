// SPDX-License-Identifier: AGPL-3.0-or-later
// Blenda - Copyright (C) 2026 the Blenda authors (see AUTHORS).
// Free software under the GNU Affero General Public License v3 or later; see LICENSE.
#include "blenda/engine/Synth.h"

namespace blenda::engine {

using namespace params;

Synth::Synth() {
    for (auto& m : macroParam_) for (auto& t : m) t.store(-1);
    for (auto& m : macroDepth_) for (auto& t : m) t.store(0.f);
}

Synth::~Synth() = default;

void Synth::prepare(double sampleRate, int maxBlock) {
    sr_ = sampleRate;
    maxBlock_ = std::max(16, maxBlock);
    for (int l = 0; l < kNumLayers; ++l) {
        engines_[size_t(l)].prepare(float(sampleRate), Layer::kMaxVoices);
        layers_[size_t(l)].prepare(float(sampleRate), maxBlock_, l);
        layers_[size_t(l)].setSources(&engines_[size_t(l)]);
    }
    reverb_.prepare(float(sampleRate));
    delay_.prepare(float(sampleRate), 2.5f);
    for (auto* b : { &bufL_, &bufR_, &revL_, &revR_, &dlyL_, &dlyR_, &wetL_, &wetR_ }) b->assign(size_t(maxBlock_), 0.f);
    master_.prepare(float(sampleRate), 30.f);
    master_.reset(dsp::dbToGain(store_.global(MasterVol)));
    reset();
}

void Synth::reset() noexcept {
    for (auto& l : layers_) l.reset();
    reverb_.reset();
    delay_.reset();
    limGain_ = 1.f;
}

void Synth::setMacroTarget(int macro, int slot, MacroTarget t) noexcept {
    if (macro < 0 || macro >= kMacros || slot < 0 || slot >= kTargetsPerMacro) return;
    if (t.param >= 0 && layerOf(t.param) < 0) t.param = -1;   // macros move layer parameters only
    macroDepth_[size_t(macro)][size_t(slot)].store(std::clamp(t.depth, -1.f, 1.f), std::memory_order_relaxed);
    macroParam_[size_t(macro)][size_t(slot)].store(t.param, std::memory_order_release);
}

MacroTarget Synth::macroTarget(int macro, int slot) const noexcept {
    return { macroParam_[size_t(macro)][size_t(slot)].load(std::memory_order_acquire),
             macroDepth_[size_t(macro)][size_t(slot)].load(std::memory_order_relaxed) };
}

void Synth::buildSnapshots() noexcept {
    for (int l = 0; l < kNumLayers; ++l)
        for (int p = 0; p < kNumLayerParams; ++p) snaps_[size_t(l)].v[p] = store_.layer(l, LayerParam(p));
    // macros: offset the target's position (0..1 of its range) by depth x macro value
    for (int m = 0; m < kMacros; ++m) {
        const float mv = store_.global(GlobalParam(Macro1 + m)) * 0.01f;
        if (mv <= 0.f) continue;
        for (int k = 0; k < kTargetsPerMacro; ++k) {
            const int target = macroParam_[size_t(m)][size_t(k)].load(std::memory_order_acquire);
            if (target < 0) continue;
            const int l = layerOf(target), p = (target - kNumGlobalParams) % kNumLayerParams;
            const Def& d = kLayerDefs[p];
            const float depth = macroDepth_[size_t(m)][size_t(k)].load(std::memory_order_relaxed);
            float& v = snaps_[size_t(l)].v[p];
            v = fromNorm(d, toNorm(d, v) + depth * mv);
        }
    }
}

void Synth::handle(const MidiEvent& e) noexcept {
    const int type = e.status & 0xF0, ch = (e.status & 0x0F) + 1;
    for (int l = 0; l < kNumLayers; ++l) {
        Layer& layer = layers_[size_t(l)];
        const LayerSnapshot& s = snaps_[size_t(l)];
        const int lch = s.i(MidiCh);
        const bool chOk = lch == 0 || lch == ch;
        switch (type) {
        case 0x90:
            if (e.d2 > 0) {
                if (layer.accepts(ch, e.d1, e.d2, s)) layer.noteOn(e.d1, float(e.d2) / 127.f, s);
                break;
            }
            [[fallthrough]];
        case 0x80:
            if (chOk) layer.noteOff(e.d1, s);   // note-offs reach every layer (zones may have changed)
            break;
        case 0xB0:
            if (!chOk) break;
            if (e.d1 == 1) layer.perf().modWheel = float(e.d2) / 127.f;
            else if (e.d1 == 64) layer.setSustain(e.d2 >= 64, s);
            else if (e.d1 == 123 || e.d1 == 120) layer.allNotesOff();
            break;
        case 0xD0:
            if (chOk) layer.perf().aftertouch = float(e.d1) / 127.f;
            break;
        case 0xE0:
            if (chOk) layer.perf().bend = (float((e.d2 << 7) | e.d1) - 8192.f) / 8192.f;
            break;
        default:
            break;
        }
    }
}

void Synth::renderSegment(float* L, float* R, int offset, int n, double tempo) noexcept {
    std::fill(revL_.begin(), revL_.begin() + n, 0.f);
    std::fill(revR_.begin(), revR_.begin() + n, 0.f);
    std::fill(dlyL_.begin(), dlyL_.begin() + n, 0.f);
    std::fill(dlyR_.begin(), dlyR_.begin() + n, 0.f);
    for (int l = 0; l < kNumLayers; ++l) {
        Layer& layer = layers_[size_t(l)];
        const LayerSnapshot& s = snaps_[size_t(l)];
        layer.render(bufL_.data(), bufR_.data(), n, s, tempo, Transport { segPpq_, segPlaying_ });
        const float s1 = s[Send1] * 0.01f, s2 = s[Send2] * 0.01f;
        float pk = 0.f;
        for (int i = 0; i < n; ++i) {
            const float a = bufL_[size_t(i)], b = bufR_[size_t(i)];
            L[offset + i] += a;
            R[offset + i] += b;
            revL_[size_t(i)] += a * s1; revR_[size_t(i)] += b * s1;
            dlyL_[size_t(i)] += a * s2; dlyR_[size_t(i)] += b * s2;
            pk = std::max(pk, std::max(std::fabs(a), std::fabs(b)));
        }
        layerPeak_[size_t(l)].store(std::max(pk, layerPeak_[size_t(l)].load(std::memory_order_relaxed) * 0.9f),
                                    std::memory_order_relaxed);
    }
    // shared reverb and delay
    reverb_.process(revL_.data(), revR_.data(), wetL_.data(), wetR_.data(), n, store_.global(RevSize) * 0.01f,
                    store_.global(RevDamp) * 0.01f, store_.global(RevPredelay) * 0.001f);
    const float rg = dsp::dbToGain(store_.global(RevLevel));
    for (int i = 0; i < n; ++i) { L[offset + i] += wetL_[size_t(i)] * rg; R[offset + i] += wetR_[size_t(i)] * rg; }
    static const float beats[] = { 0.125f, 1.f / 6.f, 0.25f, 0.375f, 1.f / 3.f, 0.5f, 0.75f, 2.f / 3.f, 1.f, 1.5f, 2.f, 4.f };
    const float secs = store_.global(DlySync) > 0.5f
        ? float(60.0 / tempo) * beats[std::clamp(int(store_.global(DlyDiv)), 0, 11)]
        : store_.global(DlyMs) * 0.001f;
    delay_.process(dlyL_.data(), dlyR_.data(), wetL_.data(), wetR_.data(), n, secs, store_.global(DlyFeedback) * 0.01f,
                   store_.global(DlyTone) * 0.01f, true);
    const float dg = dsp::dbToGain(store_.global(DlyLevel));
    for (int i = 0; i < n; ++i) { L[offset + i] += wetL_[size_t(i)] * dg; R[offset + i] += wetR_[size_t(i)] * dg; }
}

void Synth::process(float* L, float* R, int n, const MidiEvent* events, int numEvents, double hostTempo, double hostPpq,
                    bool hostPlaying) noexcept {
    std::fill(L, L + n, 0.f);
    std::fill(R, R + n, 0.f);
    const double tempo = hostTempo > 0.0 ? hostTempo : double(store_.global(Tempo));
    buildSnapshots();
    int pos = 0, ev = 0;
    while (pos < n) {
        while (ev < numEvents && events[ev].offset <= pos) handle(events[ev++]);
        int end = n;
        if (ev < numEvents) end = std::clamp(events[ev].offset, pos + 1, n);
        end = std::min(end, pos + maxBlock_);
        segPlaying_ = hostPlaying;
        segPpq_ = hostPpq + double(pos) / sr_ * tempo / 60.0;
        renderSegment(L, R, pos, end - pos, tempo);
        pos = end;
    }
    while (ev < numEvents) handle(events[ev++]);
    // master volume and a soft safety limiter (0 dBFS ceiling, fast attack, 80 ms release)
    const float mg = dsp::dbToGain(store_.global(MasterVol));
    const float rel = std::exp(-1.f / (0.08f * float(sr_)));
    float pk = 0.f;
    for (int i = 0; i < n; ++i) {
        const float g = master_.process(mg);
        float a = L[i] * g, b = R[i] * g;
        const float lvl = std::max(std::fabs(a), std::fabs(b));
        const float need = lvl > 0.97f ? 0.97f / lvl : 1.f;
        limGain_ = need < limGain_ ? need : need + (limGain_ - need) * rel;
        a *= limGain_; b *= limGain_;
        L[i] = a; R[i] = b;
        pk = std::max(pk, std::max(std::fabs(a), std::fabs(b)));
    }
    peak_.store(std::max(pk, peak_.load(std::memory_order_relaxed) * 0.9f), std::memory_order_relaxed);
    for (int l = 0; l < kNumLayers; ++l) voicesActive_[size_t(l)].store(layers_[size_t(l)].activeVoices(), std::memory_order_relaxed);
}

} // namespace blenda::engine

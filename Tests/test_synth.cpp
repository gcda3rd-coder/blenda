// SPDX-License-Identifier: AGPL-3.0-or-later
// Blenda - Copyright (C) 2026 the Blenda authors (see AUTHORS).
// Free software under the GNU Affero General Public License v3 or later; see LICENSE.
#include "TestUtil.h"

using namespace blenda;
using namespace blenda::params;
using namespace bt;

TEST(note_plays_at_the_right_pitch) {
    auto s = bench();
    auto& p = s->params();
    p.setLayer(0, O1Wave, 4.f);   // sine: a clean pitch reading
    p.setLayer(0, FiltType, 0.f);
    p.setLayer(0, Drift, 0.f);
    for (int note : { 33, 57, 69, 81, 96 }) {
        std::vector<float> L, R;
        play(*s, Script().on(0.0, note).off(0.8, note), 1.0, L, R);
        const double want = 440.0 * std::pow(2.0, (note - 69) / 12.0);
        const double got = strongestHz(L, 9600, 24000, want * 0.97, want * 1.03, want / 4000.0);
        CHECK_MSG(std::fabs(cents(got, want)) < 3.0, "note " + std::to_string(note) + ": " + std::to_string(got));
    }
    std::vector<float> L, R;
    play(*s, Script(), 1.5, L, R);   // everything released: the tail ends, voices free
    CHECK(rms(L, size_t(1.0 * SR), L.size()) < 1e-6);
    CHECK(s->activeVoices(0) == 0);
}

TEST(layers_zones_and_channels) {
    auto s = bench();
    auto& p = s->params();
    for (int l = 0; l < 2; ++l) { p.setLayer(l, On, 1.f); p.setLayer(l, O1Wave, 4.f); p.setLayer(l, FiltType, 0.f); p.setLayer(l, Drift, 0.f); }
    // split: layer 1 below C4, layer 2 from C4, layer 2 an octave up
    p.setLayer(0, KeyHi, 59.f);
    p.setLayer(1, KeyLo, 60.f);
    p.setLayer(1, Transpose, 12.f);
    std::vector<float> L, R;
    play(*s, Script().on(0.0, 48).on(0.0, 64), 0.6, L, R);
    const double a = toneAmp(L.data() + 9600, 16384, 130.81), b = toneAmp(L.data() + 9600, 16384, 659.26),
                 wrong = toneAmp(L.data() + 9600, 16384, 329.63);
    std::printf("    split: low layer %.3f, high layer (+1 oct) %.3f, untransposed %.4f\n", a, b, wrong);
    CHECK(a > 0.05 && b > 0.05 && wrong < 0.01);
    // velocity zones: layer 2 only for hard notes
    auto s2 = bench();
    auto& q = s2->params();
    for (int l = 0; l < 2; ++l) { q.setLayer(l, On, 1.f); q.setLayer(l, O1Wave, 4.f); q.setLayer(l, FiltType, 0.f); }
    q.setLayer(1, VelLo, 100.f);
    q.setLayer(1, Transpose, 7.f);
    play(*s2, Script().on(0.0, 60, 60), 0.5, L, R);
    const double soft5th = toneAmp(L.data() + 9600, 8192, 392.0);
    play(*s2, Script().off(0.0, 60).on(0.3, 60, 120), 0.8, L, R);
    const double hard5th = toneAmp(L.data() + 24000, 8192, 392.0);
    CHECK(soft5th < 0.005 && hard5th > 0.05);
    // MIDI channel: layer 1 on channel 2 only
    auto s3 = bench();
    s3->params().setLayer(0, MidiCh, 2.f);
    play(*s3, Script().on(0.0, 60, 100, 1), 0.3, L, R);
    CHECK(rms(L, 0, L.size()) < 1e-6);
    play(*s3, Script().on(0.0, 60, 100, 2), 0.3, L, R);
    CHECK(rms(L, 4800, L.size()) > 0.01);
}

TEST(polyphony_limit_and_stealing) {
    auto s = bench();
    s->params().setLayer(0, Voices, 4.f);
    s->params().setLayer(0, ARelease, 2.f);
    Script sc;
    for (int k = 0; k < 10; ++k) sc.on(0.01 * k, 48 + k);
    std::vector<float> L, R;
    play(*s, sc, 0.3, L, R);
    CHECK(s->activeVoices(0) <= 4);
    bool finite = true;
    for (float x : L) finite = finite && std::isfinite(x);
    CHECK(finite);
}

TEST(mono_legato_and_glide) {
    auto s = bench();
    auto& p = s->params();
    p.setLayer(0, O1Wave, 4.f);
    p.setLayer(0, FiltType, 0.f);
    p.setLayer(0, Drift, 0.f);
    p.setLayer(0, PolyMode, 2.f);   // legato
    p.setLayer(0, Glide, 100.f);
    std::vector<float> L, R;
    play(*s, Script().on(0.0, 57).on(0.5, 69).off(0.8, 69).off(1.2, 57), 1.4, L, R);
    CHECK(s->activeVoices(0) <= 1);
    const double before = strongestHz(L, size_t(0.3 * SR), 8192, 200, 900, 0.5);
    const double after = strongestHz(L, size_t(0.68 * SR), 4096, 200, 900, 0.5);
    const double backToFirst = strongestHz(L, size_t(0.95 * SR), 8192, 150, 900, 0.5);
    std::printf("    legato: %.1f Hz, then %.1f Hz; releasing the top note returns to %.1f Hz\n", before, after, backToFirst);
    CHECK(std::fabs(cents(before, 220.0)) < 10 && std::fabs(cents(after, 440.0)) < 10);
    CHECK(std::fabs(cents(backToFirst, 220.0)) < 10);
}

TEST(glide_only_when_playing_legato) {
    for (int mode : { 0, 1 }) {   // poly and mono
        auto s = bench();
        auto& p = s->params();
        p.setLayer(0, O1Wave, 4.f);
        p.setLayer(0, FiltType, 0.f);
        p.setLayer(0, Drift, 0.f);
        p.setLayer(0, ARelease, 0.02f);
        p.setLayer(0, PolyMode, float(mode));
        p.setLayer(0, Glide, 300.f);
        std::vector<float> L, R;
        // detached: 57 released well before 69 starts -> 69 must start on pitch, no bend in
        play(*s, Script().on(0.0, 57).off(0.3, 57).on(0.6, 69).off(1.2, 69), 1.3, L, R);
        const double fresh = strongestHz(L, size_t(0.63 * SR), 2048, 150, 900, 0.5);
        // legato: 57 still held when 69 starts -> 69 glides up from 57
        play(*s, Script().on(0.0, 57).on(0.5, 69).off(0.9, 69).off(0.9, 57), 1.0, L, R);
        const double sliding = strongestHz(L, size_t(0.52 * SR), 2048, 150, 900, 0.5);
        std::printf("    %s: detached note starts at %.1f Hz (A4 440); legato note starts at %.1f Hz (sliding)\n",
                    mode ? "mono" : "poly", fresh, sliding);
        CHECK(std::fabs(cents(fresh, 440.0)) < 10);
        CHECK(cents(sliding, 440.0) < -200);
        // a chord struck together never slides between its own notes
        play(*s, Script().on(0.0, 57).off(0.2, 57).on(0.5, 60).on(0.505, 64).on(0.51, 69), 0.7, L, R);
        if (mode == 0) {
            const double top = strongestHz(L, size_t(0.53 * SR), 4096, 400, 480, 0.5);
            std::printf("    chord: top note at %.1f Hz\n", top);
            CHECK(std::fabs(cents(top, 440.0)) < 10);
        }
    }
}

TEST(sustain_pedal_and_bend) {
    auto s = bench();
    auto& p = s->params();
    p.setLayer(0, O1Wave, 4.f);
    p.setLayer(0, FiltType, 0.f);
    p.setLayer(0, ARelease, 0.05f);
    std::vector<float> L, R;
    play(*s, Script().cc(0.0, 64, 127).on(0.01, 60).off(0.2, 60), 0.6, L, R);
    CHECK(rms(L, size_t(0.45 * SR), size_t(0.6 * SR)) > 0.05);   // still sounding: pedal down
    play(*s, Script().cc(0.0, 64, 0), 0.3, L, R);
    CHECK(rms(L, size_t(0.2 * SR), size_t(0.3 * SR)) < 1e-4);    // pedal up: released
    p.setLayer(0, Drift, 0.f);
    play(*s, Script().on(0.0, 69).bend(0.1, 16383), 0.8, L, R);
    const double bent = strongestHz(L, size_t(0.4 * SR), 16384, 400, 520, 0.25);
    std::printf("    full bend up (range 2 st): %.1f Hz (B4 = 493.9)\n", bent);
    CHECK(std::fabs(cents(bent, 493.88)) < 5);
}

TEST(macros_move_layer_parameters) {
    auto s = bench();
    auto& p = s->params();
    const int cut1 = layerIndex(0, Cutoff), vol2 = layerIndex(1, Volume);
    s->setMacroTarget(0, 0, { cut1, -0.5f });
    s->setMacroTarget(0, 1, { vol2, 0.2f });
    s->setMacroTarget(0, 2, { globalIndex(MasterVol), 1.f });   // globals are refused
    CHECK(s->macroTarget(0, 2).param == -1);
    std::vector<float> L, R;
    play(*s, Script(), 0.01, L, R);
    const float baseCut = s->snapshot(0)[Cutoff];
    p.setGlobal(Macro1, 100.f);
    play(*s, Script(), 0.01, L, R);
    const float macroCut = s->snapshot(0)[Cutoff];
    std::printf("    macro 1 at 100%%: layer 1 cutoff %.0f -> %.0f Hz, layer 2 volume %.1f dB\n", double(baseCut),
                double(macroCut), double(s->snapshot(1)[Volume]));
    CHECK(macroCut < baseCut * 0.1f);
    CHECK(s->snapshot(1)[Volume] > p.layer(1, Volume));
    CHECK(std::fabs(p.layer(0, Cutoff) - baseCut) < 1e-3f);   // the stored value is never rewritten
}

TEST(unison_is_wide_and_layers_have_own_effects) {
    auto s = bench();
    auto& p = s->params();
    p.setLayer(0, Unison, 7.f);
    p.setLayer(0, UniSpread, 100.f);
    std::vector<float> L, R;
    play(*s, Script().on(0.0, 60), 0.6, L, R);
    double c = 0, el = 0, er = 0;
    for (size_t i = 9600; i < L.size(); ++i) { c += L[i] * R[i]; el += L[i] * L[i]; er += R[i] * R[i]; }
    const double corr = c / std::sqrt(el * er);
    std::printf("    7-voice unison stereo correlation %.2f\n", corr);
    CHECK(corr < 0.9);
    // each layer's effects are its own: layer 2's delay does not touch layer 1
    auto s2 = bench();
    auto& q = s2->params();
    q.setLayer(1, On, 1.f);
    q.setLayer(1, KeyLo, 72.f);
    q.setLayer(1, Fx1Type, 7.f);   // delay on layer 2 only
    q.setLayer(1, Fx1Mix, 100.f);
    q.setLayer(0, KeyHi, 71.f);
    q.setLayer(0, ARelease, 0.01f);
    play(*s2, Script().on(0.0, 60).off(0.1, 60), 1.0, L, R);
    CHECK(rms(L, size_t(0.4 * SR), size_t(1.0 * SR)) < 1e-4);   // layer 1 only: dry, no echoes
    q.setLayer(1, ARelease, 0.01f);
    play(*s2, Script().on(0.0, 76).off(0.1, 76), 1.5, L, R);
    CHECK(rms(L, size_t(0.4 * SR), size_t(1.5 * SR)) > 1e-3);   // layer 2: echoes continue
}

TEST(full_patch_is_realtime_safe_and_never_clips) {
    auto s = bench(128);
    auto& p = s->params();
    for (int l = 0; l < kNumLayers; ++l) {
        p.setLayer(l, On, 1.f);
        p.setLayer(l, Unison, 7.f);
        p.setLayer(l, Volume, 6.f);
        p.setLayer(l, Send1, 60.f);
        p.setLayer(l, Send2, 40.f);
        p.setLayer(l, Fx1Type, float(1 + l * 3));
        p.setLayer(l, Fx2Type, float(2 + l * 3));
        p.setLayer(l, Fx3Type, float(3 + l * 3));
        p.setLayer(l, Reso, 90.f);
    }
    p.setGlobal(MasterVol, 6.f);
    Script sc;
    for (int k = 0; k < 16; ++k) sc.on(0.02 * k, 36 + k * 3, 127);
    std::vector<float> L, R;
    const long before = allocationsDuringGuard();
    play(*s, sc, 2.0, L, R, 128, 120.0, true);
    CHECK(allocationsDuringGuard() == before);
    double peak = 0;
    bool finite = true;
    for (size_t i = 0; i < L.size(); ++i) { peak = std::max(peak, double(std::max(std::fabs(L[i]), std::fabs(R[i])))); finite = finite && std::isfinite(L[i]); }
    int voices = 0;
    for (int l = 0; l < kNumLayers; ++l) voices += s->activeVoices(l);
    std::printf("    4 layers x 16 notes x 7 unison, 12 effects: peak %.3f, %d voices\n", peak, voices);
    CHECK(finite);
    CHECK(peak <= 1.0);
}

TEST(lfo2_routes_to_its_destination) {
    using namespace blenda::params;
    std::vector<float> L, R;
    // pan: 1 Hz, full depth -> left and right alternate
    auto s = bench();
    auto& p = s->params();
    p.setLayer(0, O1Wave, 4.f);
    p.setLayer(0, L2Shape, 0.f);
    p.setLayer(0, L2Rate, 1.f);
    p.setLayer(0, L2Dest, 4.f);
    p.setLayer(0, L2Amount, 100.f);
    play(*s, Script().on(0.0, 60), 1.0, L, R);
    const double l1 = rms(L, size_t(0.2 * SR), size_t(0.3 * SR)), r1 = rms(R, size_t(0.2 * SR), size_t(0.3 * SR));
    const double l2 = rms(L, size_t(0.7 * SR), size_t(0.8 * SR)), r2 = rms(R, size_t(0.7 * SR), size_t(0.8 * SR));
    std::printf("    LFO2 -> pan: at 0.25 s L/R %.2f, at 0.75 s L/R %.2f\n", l1 / r1, l2 / r2);
    CHECK((l1 / r1 > 2.0 && l2 / r2 < 0.5) || (l1 / r1 < 0.5 && l2 / r2 > 2.0));
    // pitch: +/-1 semitone at 25%
    p.setLayer(0, L2Dest, 1.f);
    p.setLayer(0, L2Amount, 25.f / 3.f);   // 12 st * 1/12 = 1 semitone
    p.setLayer(0, L2Shape, 4.f);           // square: two steady pitches
    p.setLayer(0, Drift, 0.f);
    play(*s, Script().off(0.0, 60).on(0.3, 60), 1.3, L, R);
    const double a = strongestHz(L, size_t(0.32 * SR), 16384, 240, 290, 0.25), b = strongestHz(L, size_t(0.82 * SR), 16384, 240, 290, 0.25);
    std::printf("    LFO2 -> pitch (square, 1 st): %.1f Hz and %.1f Hz\n", a, b);
    CHECK(std::fabs(std::fabs(cents(a, b)) - 200.0) < 15.0);
}

TEST(arpeggiator_plays_patterns_in_time) {
    using namespace blenda::params;
    auto s = bench(128);
    auto& p = s->params();
    p.setLayer(0, O1Wave, 4.f);
    p.setLayer(0, FiltType, 0.f);
    p.setLayer(0, Drift, 0.f);
    p.setLayer(0, ARelease, 0.01f);
    p.setLayer(0, ArpOn, 1.f);
    p.setLayer(0, ArpRate, 5.f);    // 1/8 at 120 bpm = 0.25 s
    p.setLayer(0, ArpGate, 50.f);
    p.setLayer(0, ArpMode, 0.f);    // up
    p.setGlobal(Tempo, 120.f);
    std::vector<float> L, R;
    play(*s, Script().on(0.0, 60).on(0.0, 64).on(0.0, 67), 1.0, L, R, 128, 120.0);
    // steps at 0, 0.25, 0.5, 0.75 s: C E G C, each sounding for half a step
    const double f[4] = { 261.63, 329.63, 392.0, 261.63 };
    for (int k = 0; k < 4; ++k) {
        const size_t a = size_t((0.25 * k + 0.02) * SR);
        const double got = strongestHz(L, a, 4096, 200, 450, 0.5);
        CHECK_MSG(std::fabs(cents(got, f[k])) < 30, "step " + std::to_string(k) + " " + std::to_string(got));
        CHECK(rms(L, size_t((0.25 * k + 0.16) * SR), size_t((0.25 * k + 0.24) * SR)) < 0.01);   // gate closed
    }
    // a step pattern with "Off" on step 2: silence there
    p.setLayer(0, ArpS2, 0.f);
    play(*s, Script().off(0.0, 60).off(0.0, 64).off(0.0, 67).on(0.1, 60), 1.2, L, R, 128, 120.0);
    const double st1 = rms(L, size_t(0.12 * SR), size_t(0.2 * SR)), st2 = rms(L, size_t(0.37 * SR), size_t(0.45 * SR)),
                 st3 = rms(L, size_t(0.62 * SR), size_t(0.7 * SR));
    std::printf("    arp: C-E-G in 1/8 steps; step pattern with step 2 off: %.3f %.4f %.3f\n", st1, st2, st3);
    CHECK(st1 > 0.03 && st2 < 0.005 && st3 > 0.03);
    // host sync: playing from ppq 0.1 -> the first step lands on the next 1/8 (ppq 0.5 = 0.2 s later)
    auto h = bench(128);
    auto& q = h->params();
    q.setLayer(0, O1Wave, 4.f);
    q.setLayer(0, ArpOn, 1.f);
    q.setLayer(0, ArpRate, 5.f);
    q.setLayer(0, ARelease, 0.01f);
    std::vector<blenda::engine::MidiEvent> ev = { { 0, 0x90, 60, 100 } };
    std::vector<float> l(4800), r(4800);
    double ppq = 0.1;
    int firstSound = -1;
    for (int blk = 0; blk < 100; ++blk) {
        h->process(l.data(), r.data(), 128, blk == 0 ? ev.data() : nullptr, blk == 0 ? 1 : 0, 120.0, ppq, true);
        for (int i = 0; i < 128 && firstSound < 0; ++i) if (std::fabs(l[size_t(i)]) > 1e-3f) firstSound = blk * 128 + i;
        ppq += 128.0 / SR * 2.0;
    }
    std::printf("    host sync: first arp note at %.3f s (next 1/8 at 0.200 s)\n", firstSound / SR);
    CHECK(firstSound > 0 && std::fabs(firstSound / SR - 0.2) < 0.003);
}

namespace {
// A stand-in for a hosted plugin: records what it receives and outputs a steady level while notes are held.
struct FakeExternal final : engine::ExternalSource {
    std::vector<int> ons, offs;
    std::vector<std::pair<int, float>> ccs;
    float bend = 0.f;
    int held = 0, allOff = 0;
    void noteOn(int n, float) noexcept override { ons.push_back(n); ++held; }
    void noteOff(int n) noexcept override { offs.push_back(n); held = std::max(0, held - 1); }
    void controller(int cc, float v) noexcept override { ccs.push_back({ cc, v }); }
    void pitchBend(float b) noexcept override { bend = b; }
    void allNotesOff() noexcept override { ++allOff; held = 0; }
    void render(float* L, float* R, int n) noexcept override {
        for (int i = 0; i < n; ++i) { L[i] += held ? 0.25f : 0.f; R[i] += held ? 0.25f : 0.f; }
    }
};
}

TEST(external_instrument_replaces_a_layers_voices) {
    auto s = bench();
    auto& p = s->params();
    p.setLayer(0, On, 1.f);
    p.setLayer(0, KeyLo, 60.f);       // zone: from C4 up
    p.setLayer(0, Transpose, -12.f);  // an octave down
    FakeExternal ext;
    s->setExternal(0, &ext);
    CHECK(s->external(0) == &ext);
    std::vector<float> L, R;
    play(*s, Script().on(0.0, 64).on(0.0, 40).off(0.3, 64), 0.6, L, R);
    CHECK(ext.ons.size() == 1 && ext.ons[0] == 52);      // the zone kept note 40 out; transposed down
    CHECK(ext.offs.size() == 1 && ext.offs[0] == 52);    // the note off follows the transposed note
    CHECK(rms(L, 4800, 9600) > 0.01);                    // its sound comes through the layer (FX, volume, pan)
    CHECK(s->activeVoices(0) == 0);                      // Blenda's own voices stay silent
    s->setExternal(0, nullptr);
    CHECK(s->external(0) == nullptr);
    CHECK(ext.allOff >= 1);                              // removing it stops its notes
}

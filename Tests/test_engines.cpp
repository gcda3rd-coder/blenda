// SPDX-License-Identifier: AGPL-3.0-or-later
// Blenda - Copyright (C) 2026 the Blenda authors (see AUTHORS).
// Free software under the GNU Affero General Public License v3 or later; see LICENSE.
#include "TestUtil.h"

using namespace blenda;
using namespace blenda::params;
using namespace blenda::engine;
using namespace bt;

namespace {
std::unique_ptr<Synth> engineBench(int engine, std::initializer_list<std::pair<int, float>> e = {}) {
    auto s = bench();
    auto& p = s->params();
    p.setLayer(0, params::Engine, float(engine));
    float d[8];
    engineDefaults(engine, d);
    for (int k = 0; k < 8; ++k) p.setLayer(0, LayerParam(E1 + k), d[k]);
    for (auto& kv : e) p.setLayer(0, LayerParam(E1 + kv.first), kv.second);
    p.setLayer(0, FiltType, 0.f);
    p.setLayer(0, Drift, 0.f);
    p.setLayer(0, ASustain, 100.f);
    p.setLayer(0, ARelease, 0.2f);
    return s;
}

double peakOf(const std::vector<float>& x) { double m = 0; for (float v : x) m = std::max(m, double(std::fabs(v))); return m; }

// sine zone at a root, amplitude a, frames n, optional loop over the whole thing
std::vector<float> sineData(double hz, double a, int n) {
    std::vector<float> x(static_cast<size_t>(n));
    for (int i = 0; i < n; ++i) x[size_t(i)] = float(a * std::sin(2 * PI * hz * i / 48000.0));
    return x;
}
} // namespace

TEST(every_engine_plays_in_tune_and_at_a_sane_level) {
    // pitched engines: the strongest component near the expected fundamental, and a level close to analog
    struct Case { int engine; const char* name; std::initializer_list<std::pair<int, float>> e; double ratio; };
    const Case cases[] = {
        { kAnalog, "analog saw", {}, 1.0 },
        { kPluck, "pluck", {}, 1.0 },
        { kMallet, "mallet (marimba)", { { 0, 0.f } }, 1.0 },
        { kFm, "FM", {}, 1.0 },
        { kOrgan, "organ 8' only", { { 0, 0.f }, { 1, 0.f }, { 2, 100.f } }, 1.0 },
        { kOrgan, "organ 16' only", { { 0, 100.f }, { 1, 0.f }, { 2, 0.f } }, 0.5 },
        { kChoir, "choir", {}, 1.0 },
        { kGranular, "granular (bowed table)", { { 4, 0.f } }, 1.0 },
    };
    for (const auto& c : cases) {
        auto s = engineBench(c.engine, c.e);
        if (c.engine == kGranular) s->params().setLayer(0, Source, 2.f);
        std::vector<float> L, R;
        play(*s, Script().on(0.0, 57).off(1.2, 57), 1.6, L, R);
        const double want = 220.0 * c.ratio;
        double got;
        if (c.engine == kGranular) {   // grain clouds smear the line: use the energy centre of the band
            double num = 0, den = 0;
            for (double f = want * 0.9; f <= want * 1.1; f += 0.5) { const double a = toneAmp(L.data() + size_t(0.3 * SR), 32768, f); num += a * a * f; den += a * a; }
            got = num / den;
        } else {
            got = strongestHz(L, size_t(0.3 * SR), 32768, want * 0.95, want * 1.05, 0.1);
        }
        // an ensemble (choir singers, grains) is naturally spread around the pitch
        const double tol = c.engine == kChoir || c.engine == kGranular ? 15.0 : 6.0;
        const double level = rms(L, size_t(0.1 * SR), size_t(0.6 * SR));
        bool finite = true;
        for (float x : L) finite = finite && std::isfinite(x);
        std::printf("    %-24s pitch %7.2f Hz (%+5.1f cents)  level %5.1f dBFS  peak %.2f\n", c.name, got, cents(got, want),
                    20 * std::log10(level + 1e-9), peakOf(L));
        CHECK_MSG(std::fabs(cents(got, want)) < tol, c.name);
        CHECK_MSG(finite && level > 0.02 && peakOf(L) < 0.99, c.name);
        CHECK_MSG(rms(L, size_t(1.5 * SR), L.size()) < level * 0.05, std::string(c.name) + " did not stop after release");
    }
}

TEST(pluck_is_in_tune_across_the_range_and_decays_naturally) {
    auto s = engineBench(kPluck, { { 5, 0.f } });
    for (int note : { 28, 40, 52, 64, 76, 88 }) {
        std::vector<float> L, R;
        play(*s, Script().on(0.0, note), 1.0, L, R);
        const double want = 440.0 * std::pow(2.0, (note - 69) / 12.0);
        const double got = strongestHz(L, size_t(0.15 * SR), 32768, want * 0.96, want * 1.04, want / 20000.0);
        CHECK_MSG(std::fabs(cents(got, want)) < 4.0, "pluck note " + std::to_string(note) + " at " + std::to_string(got));
        play(*s, Script().off(0.0, note), 0.4, L, R);
    }
    // a plucked string decays on its own while the key is held, and the high harmonics die first
    std::vector<float> L, R;
    play(*s, Script().on(0.0, 45), 3.0, L, R);
    const double early = rms(L, size_t(0.05 * SR), size_t(0.25 * SR)), late = rms(L, size_t(2.5 * SR), size_t(3.0 * SR));
    const double hiEarly = toneAmp(L.data() + size_t(0.05 * SR), 8192, 110.0 * 8), loEarly = toneAmp(L.data() + size_t(0.05 * SR), 8192, 110.0);
    const double hiLate = toneAmp(L.data() + size_t(2.0 * SR), 8192, 110.0 * 8), loLate = toneAmp(L.data() + size_t(2.0 * SR), 8192, 110.0);
    std::printf("    pluck A2: level falls %.1f dB over 2.5 s; 8th harmonic relative to fundamental %.1f dB -> %.1f dB\n",
                20 * std::log10(late / early), 20 * std::log10(hiEarly / loEarly), 20 * std::log10(hiLate / loLate));
    CHECK(late < early * 0.5);
    CHECK(hiLate / loLate < hiEarly / loEarly);
}

TEST(mallet_models_use_their_overtones) {
    // marimba: the 4th partial (ratio 3.99) is present; vibraphone's is at 4.0, glockenspiel has 2.71
    auto s = engineBench(kMallet, { { 0, 0.f }, { 1, 90.f } });
    std::vector<float> L, R;
    play(*s, Script().on(0.0, 60), 0.6, L, R);
    const double f0 = 261.63;
    const double fund = toneAmp(L.data(), 4096, f0), p2 = toneAmp(L.data(), 4096, f0 * 3.99),
                 harm2 = toneAmp(L.data(), 4096, f0 * 2.0);
    std::printf("    marimba C4: partial 3.99 at %.1f dB, (absent) 2nd harmonic at %.1f dB, rel. to fundamental\n",
                20 * std::log10(p2 / fund), 20 * std::log10(harm2 / fund + 1e-9));
    CHECK(p2 > fund * 0.05);
    CHECK(harm2 < fund * 0.05);
    auto g = engineBench(kMallet, { { 0, 30.f }, { 1, 90.f } });   // glockenspiel
    play(*g, Script().on(0.0, 72), 0.6, L, R);
    const double gf = toneAmp(L.data(), 4096, 523.25), g2 = toneAmp(L.data(), 4096, 523.25 * 2.71);
    CHECK(g2 > gf * 0.05);
    // a softer mallet is darker
    auto soft = engineBench(kMallet, { { 0, 0.f }, { 1, 0.f } });
    play(*soft, Script().on(0.0, 60), 0.6, L, R);
    const double sf = toneAmp(L.data(), 4096, f0), s2 = toneAmp(L.data(), 4096, f0 * 3.99);
    std::printf("    soft mallet: partial 3.99 at %.1f dB (hard: %.1f dB)\n", 20 * std::log10(s2 / sf), 20 * std::log10(p2 / fund));
    CHECK(s2 / sf < p2 / fund);
}

TEST(choir_vowels_have_their_formants) {
    // "ah" has a strong first formant near 650-800 Hz; "ee" puts energy near 2 kHz and little near 700 Hz
    auto band = [](const std::vector<float>& x, double lo, double hi) {
        double e = 0;
        for (double f = lo; f <= hi; f += 110.0) e += toneAmp(x.data() + size_t(0.3 * SR), 16384, f);
        return e;
    };
    std::vector<float> L, R;
    auto a = engineBench(kChoir, { { 0, 0.f }, { 7, 0.f }, { 1, 0.f } });
    play(*a, Script().on(0.0, 45), 0.8, L, R);   // A2 = 110 Hz: harmonics every 110 Hz
    const double aLow = band(L, 550, 880), aHigh = band(L, 1870, 2310);
    auto i = engineBench(kChoir, { { 0, 50.f }, { 7, 0.f }, { 1, 0.f } });
    play(*i, Script().on(0.0, 45), 0.8, L, R);
    const double iLow = band(L, 550, 880), iHigh = band(L, 1870, 2310);
    std::printf("    choir 'ah': 550-880 Hz vs 1.9-2.3 kHz = %.1f dB;  'ee': %.1f dB\n", 20 * std::log10(aLow / aHigh),
                20 * std::log10(iLow / iHigh));
    CHECK(aLow / aHigh > 2.0 * (iLow / iHigh));   // at least 6 dB of vowel colour difference
}

TEST(fm_ratios_make_the_right_partials) {
    // stack B -> A -> C with A at ratio 1: harmonic spectrum (partials at multiples of f0)
    auto s = engineBench(kFm, { { 0, 0.f }, { 1, 6.25f }, { 2, 50.f }, { 4, 0.f }, { 6, 100.f }, { 7, 0.f } });
    std::vector<float> L, R;
    play(*s, Script().on(0.0, 57), 0.6, L, R);
    const double h2 = toneAmp(L.data() + 4800, 16384, 440.0), off = toneAmp(L.data() + 4800, 16384, 330.0);
    std::printf("    FM 1:1: 2nd harmonic %.3f, inharmonic 1.5x %.4f\n", h2, off);
    CHECK(h2 > 0.02 && off < h2 * 0.05);
}

TEST(sample_engine_layers_round_robin_and_loops) {
    SampleBank bank;
    const int inst = bank.addInstrument("Test", "Pianos", "generated");
    // two velocity layers at root 60 (soft = quiet 261.63 Hz, hard = loud, plus a 2nd harmonic for "brightness")
    SampleZone soft; soft.root = 60; soft.loKey = 48; soft.hiKey = 72; soft.loVel = 1; soft.hiVel = 80;
    bank.addZone(inst, soft, sineData(261.63, 0.2, 48000), {});
    SampleZone hard = soft; hard.loVel = 81; hard.hiVel = 127;
    auto hd = sineData(261.63, 0.5, 48000);
    auto h2 = sineData(523.25, 0.25, 48000);
    for (size_t k = 0; k < hd.size(); ++k) hd[k] += h2[k];
    bank.addZone(inst, hard, hd, {});
    // round robins on a separate instrument: two takes with different levels
    const int rr = bank.addInstrument("RR");
    SampleZone a; a.root = 60;
    bank.addZone(rr, a, sineData(261.63, 0.1, 24000), {});
    bank.addZone(rr, a, sineData(261.63, 0.4, 24000), {});
    // a looped zone: 0.1 s of sine (exactly 26.163 cycles is not an integer: loop on 4800 frames anyway)
    const int lp = bank.addInstrument("Loop");
    SampleZone z; z.root = 69; z.loopStart = 0; z.loopEnd = 4799;
    bank.addZone(lp, z, sineData(440.0, 0.3, 4800), {});

    auto s = engineBench(kSample, { { 7, 0.f } });   // no velocity blending first
    s->setSampleBank(&bank);
    std::vector<float> L, R;
    play(*s, Script().on(0.0, 64, 40).off(0.4, 64), 0.6, L, R);
    const double softFund = toneAmp(L.data() + 4800, 8192, 329.63), soft2 = toneAmp(L.data() + 4800, 8192, 659.26);
    play(*s, Script().on(0.0, 64, 120).off(0.4, 64), 0.6, L, R);
    const double hardFund = toneAmp(L.data() + 4800, 8192, 329.63), hard2 = toneAmp(L.data() + 4800, 8192, 659.26);
    std::printf("    sample E4 from a C4 zone: soft layer 2nd harmonic %.4f, hard layer %.3f\n", soft2, hard2);
    CHECK(softFund > 0.01 && soft2 < softFund * 0.01);           // soft layer, transposed to E4 correctly
    CHECK(hard2 > hardFund * 0.3);                                 // hard layer picked
    // velocity blending: just under the boundary, some of the hard layer comes in
    s->params().setLayer(0, E8, 100.f);
    play(*s, Script().on(0.0, 64, 79).off(0.4, 64), 0.6, L, R);
    const double near2 = toneAmp(L.data() + 4800, 8192, 659.26), nearF = toneAmp(L.data() + 4800, 8192, 329.63);
    play(*s, Script().on(0.0, 64, 20).off(0.4, 64), 0.6, L, R);
    const double far2 = toneAmp(L.data() + 4800, 8192, 659.26);
    std::printf("    velocity 79 (edge of soft layer) blends in the hard layer: 2nd harmonic %.3f (velocity 20: %.4f)\n", near2, far2);
    CHECK(near2 > nearF * 0.1 && far2 < near2 * 0.1);
    // round robin: consecutive hits alternate between the two takes
    s->params().setLayer(0, Source, 1.f);
    double lv[4];
    for (int k = 0; k < 4; ++k) {
        play(*s, Script().on(0.0, 60, 100).off(0.2, 60), 0.4, L, R);
        lv[k] = rms(L, 2400, 7200);
    }
    std::printf("    round robin levels: %.3f %.3f %.3f %.3f\n", lv[0], lv[1], lv[2], lv[3]);
    CHECK(std::fabs(lv[0] - lv[1]) > 0.05 && std::fabs(lv[0] - lv[2]) < 0.01);
    // loop: a 0.1 s sample keeps sounding while held
    s->params().setLayer(0, Source, 2.f);
    play(*s, Script().on(0.0, 69, 100), 1.0, L, R);
    CHECK(rms(L, size_t(0.8 * SR), size_t(1.0 * SR)) > 0.05);
    s->params().setLayer(0, E4, 0.f);   // loop off: one-shot
    play(*s, Script().off(0.0, 69).on(0.3, 69, 100), 1.0, L, R);
    CHECK(rms(L, size_t(0.6 * SR), size_t(1.0 * SR)) < 1e-4);
}

TEST(sample_restrike_does_not_click) {
    // a note struck again while its sound still rings (in its release): the old sound fades out in a few ms
    // instead of being cut. A steady 220 Hz tone has a constant sample-to-sample change; a cut shows as a jump.
    SampleBank bank;
    const int inst = bank.addInstrument("Tone");
    SampleZone z; z.root = 57;
    bank.addZone(inst, z, sineData(220.0, 0.5, 96000), {});
    auto s = engineBench(kSample, { { 7, 0.f } });
    s->setSampleBank(&bank);
    s->params().setLayer(0, ARelease, 2.f);
    std::vector<float> L, R;
    // struck again 0.3 s in (0.1 s after its release), at a lower velocity, mid-cycle
    play(*s, Script().on(0.0, 57, 120).off(0.2, 57).on(0.30113, 57, 60), 0.6, L, R);
    const size_t at = size_t(0.30113 * SR);
    double worst = 0.0, typical = 0.0;
    for (size_t i = at - 2400; i < at - 400; ++i) typical = std::max(typical, double(std::fabs(L[i + 1] - L[i])));
    for (size_t i = at - 64; i < at + 960; ++i) worst = std::max(worst, double(std::fabs(L[i + 1] - L[i])));
    std::printf("    re-strike: biggest step %.4f (steady tone %.4f)\n", worst, typical);
    CHECK(worst < typical * 2.5);
}

TEST(all_engines_realtime_safe_with_four_layers) {
    auto s = bench(128);
    auto& p = s->params();
    const int engines[4] = { kGranular, kPluck, kChoir, kFm };
    for (int l = 0; l < kNumLayers; ++l) {
        p.setLayer(l, On, 1.f);
        p.setLayer(l, params::Engine, float(engines[l]));
        p.setLayer(l, Unison, 3.f);
        float d[8];
        engineDefaults(engines[l], d);
        for (int k = 0; k < 8; ++k) p.setLayer(l, LayerParam(E1 + k), d[k]);
        p.setLayer(l, E4, 100.f);   // dense grains, far pick, many singers...
    }
    Script sc;
    for (int k = 0; k < 12; ++k) sc.on(0.03 * k, 40 + k * 4, 110);
    std::vector<float> L, R;
    const long before = allocationsDuringGuard();
    play(*s, sc, 2.0, L, R, 128, 120.0, true);
    CHECK(allocationsDuringGuard() == before);
    bool finite = true;
    for (float x : L) finite = finite && std::isfinite(x);
    CHECK(finite && peakOf(L) <= 1.0);
}

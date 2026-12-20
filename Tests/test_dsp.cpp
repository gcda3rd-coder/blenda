// SPDX-License-Identifier: AGPL-3.0-or-later
// Blenda - Copyright (C) 2026 the Blenda authors (see AUTHORS).
// Free software under the GNU Affero General Public License v3 or later; see LICENSE.
#include "TestUtil.h"
#include "blenda/dsp/Effects.h"
#include "blenda/dsp/Envelope.h"
#include "blenda/dsp/Filters.h"
#include "blenda/dsp/Oscillators.h"

using namespace blenda;
using namespace bt;

TEST(oscillators_pitch_and_aliasing) {
    const float f0 = 3520.f;   // high note: aliasing would be easy to see
    for (int w = 0; w < 4; ++w) {
        dsp::Oscillator o;
        std::vector<float> x(48000);
        bool wr;
        for (auto& v : x) v = o.process(dsp::Wave(w), f0 / float(SR), 0.3f, wr);
        const double fund = toneAmp(x.data() + 8000, 32768, f0);
        // largest component that is not a harmonic of f0 (an alias)
        double worstAlias = 0;
        for (double f = 200; f < 20000; f += 37.0) {
            const double nearest = std::round(f / f0) * f0;
            if (std::fabs(f - nearest) < 150) continue;
            worstAlias = std::max(worstAlias, toneAmp(x.data() + 8000, 32768, f));
        }
        const double db = 20 * std::log10(worstAlias / fund + 1e-12);
        std::printf("    wave %d at %.0f Hz: worst alias %.1f dB below the fundamental\n", w, double(f0), -db);
        CHECK(db < -40.0);
    }
}

TEST(ladder_filter_response) {
    dsp::LadderFilter f;
    const float g = dsp::LadderFilter::coeff(1000.f, float(SR));
    auto gainAt = [&](float hz, float res) {
        f.reset();
        double acc = 0;
        for (int i = 0; i < 48000; ++i) {
            const float y = f.process(0.1f * std::sin(float(2 * PI * hz * i / SR)), g, res, 1.f);
            if (i > 24000) acc += double(y) * y;
        }
        return 20 * std::log10(std::sqrt(acc / 24000) / (0.1 / std::sqrt(2.0)));
    };
    const double pass = gainAt(100, 0.f), cut = gainAt(1000, 0.f), stop = gainAt(8000, 0.f), peak = gainAt(1000, 0.9f);
    std::printf("    ladder 1 kHz: 100 Hz %+.1f dB, 1 kHz %+.1f dB, 8 kHz %+.1f dB, 1 kHz with resonance %+.1f dB\n", pass, cut, stop, peak);
    CHECK(std::fabs(pass) < 2.0);
    CHECK(stop < -45.0);       // 24 dB/octave: 3 octaves above cutoff
    CHECK(peak > cut + 6.0);
    // self-oscillation at full resonance
    f.reset();
    std::vector<float> y(48000);
    for (int i = 0; i < 48000; ++i) y[size_t(i)] = f.process(i < 10 ? 0.5f : 0.f, g, 1.f, 1.f);
    CHECK(rms(y, 24000, 48000) > 0.01);
}

TEST(envelope_times) {
    dsp::Adsr e;
    e.prepare(float(SR));
    e.set(0.1f, 0.2f, 0.5f, 0.3f);
    e.gate(true);
    int toPeak = 0;
    while (e.stage() == dsp::Adsr::Stage::Attack && toPeak < 100000) { e.process(); ++toPeak; }
    std::printf("    attack 100 ms reached full level in %.1f ms\n", toPeak * 1000.0 / SR);
    CHECK(std::fabs(toPeak / SR - 0.1) < 0.005);
    for (int i = 0; i < 48000; ++i) e.process();
    CHECK(std::fabs(e.value() - 0.5f) < 1e-3f);
    e.gate(false);
    int toSilent = 0;
    while (e.active() && toSilent < 200000) { e.process(); ++toSilent; }
    // release time = time to fall 40 dB; from sustain 0.5 to fully silent (-80 dBFS) is about 74/40 of it
    std::printf("    release 300 ms from sustain 0.5: silent after %.0f ms (expected ~555)\n", toSilent * 1000.0 / SR);
    CHECK(std::fabs(toSilent / SR - 0.3 * 74.0 / 40.0) < 0.03);
}

TEST(every_effect_is_stable) {
    for (int t = 1; t < int(dsp::FxType::Count); ++t) {
        dsp::EffectSlot fx;
        fx.prepare(float(SR));
        std::vector<float> L(96000), R(96000);
        for (size_t i = 0; i < L.size(); ++i) {
            const float x = i < 48000 ? 0.4f * std::sin(float(2 * PI * 220 * double(i) / SR)) : 0.f;
            L[i] = R[i] = x;
        }
        // extreme settings
        for (int pos = 0; pos < 96000; pos += 256)
            fx.process(dsp::FxType(t), L.data() + pos, R.data() + pos, 256, 1.f, 1.f, 1.f, 1.f, 120.0);
        bool finite = true;
        double peak = 0;
        for (size_t i = 0; i < L.size(); ++i) { finite = finite && std::isfinite(L[i]) && std::isfinite(R[i]); peak = std::max(peak, double(std::fabs(L[i]))); }
        CHECK_MSG(finite && peak < 8.0, "effect " + std::to_string(t) + " unstable, peak " + std::to_string(peak));
    }
}

TEST(reverb_decays) {
    dsp::Reverb r;
    r.prepare(float(SR));
    std::vector<float> in(int(SR * 6), 0.f), L(in.size()), R(in.size());
    in[100] = 1.f;
    r.process(in.data(), in.data(), L.data(), R.data(), int(in.size()), 0.5f, 0.4f, 0.01f);
    const double early = rms(L, size_t(SR * 0.1), size_t(SR * 0.4)), late = rms(L, size_t(SR * 5.0), size_t(SR * 6.0));
    std::printf("    reverb tail: early %.4f, after 5 s %.6f\n", early, late);
    CHECK(early > 1e-3);
    CHECK(late < early * 0.01);
    double corr = 0, el = 0, er = 0;
    for (size_t i = size_t(SR * 0.1); i < size_t(SR * 1.0); ++i) { corr += L[i] * R[i]; el += L[i] * L[i]; er += R[i] * R[i]; }
    CHECK(std::fabs(corr / std::sqrt(el * er)) < 0.6);   // decorrelated: a wide stereo tail
}

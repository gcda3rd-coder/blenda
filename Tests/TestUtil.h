// SPDX-License-Identifier: AGPL-3.0-or-later
// Blenda - Copyright (C) 2026 the Blenda authors (see AUTHORS).
// Free software under the GNU Affero General Public License v3 or later; see LICENSE.
#pragma once

#include "TestHarness.h"
#include "blenda/engine/Synth.h"

#include <cmath>
#include <memory>
#include <vector>

namespace bt {
using lyrtest::AllocationGuard;
using lyrtest::allocationsDuringGuard;

constexpr double SR = 48000.0;
constexpr double PI = 3.14159265358979323846;

inline double toneAmp(const float* x, int n, double f, double sr = SR) {
    double re = 0, im = 0;
    for (int i = 0; i < n; ++i) {
        const double w = 0.5 - 0.5 * std::cos(2 * PI * i / (n - 1));
        re += w * x[i] * std::cos(2 * PI * f * i / sr);
        im += w * x[i] * std::sin(2 * PI * f * i / sr);
    }
    return 2.0 * std::sqrt(re * re + im * im) / (0.5 * n);
}

inline double strongestHz(const std::vector<float>& x, size_t a, int len, double lo, double hi, double step = 0.25) {
    double best = 0, bf = 0;
    for (double f = lo; f <= hi; f += step) {
        const double m = toneAmp(x.data() + a, len, f);
        if (m > best) { best = m; bf = f; }
    }
    return bf;
}

inline double rms(const std::vector<float>& x, size_t a, size_t b) {
    double s = 0;
    for (size_t i = a; i < b; ++i) s += double(x[i]) * x[i];
    return std::sqrt(s / double(std::max<size_t>(1, b - a)));
}

inline double cents(double f, double ref) { return 1200.0 * std::log2(f / ref); }

// A synth with only layer 1 on, its reverb and delay sends at 0, effects off: a clean test bench.
inline std::unique_ptr<blenda::engine::Synth> bench(int block = 256) {
    using namespace blenda::params;
    auto s = std::make_unique<blenda::engine::Synth>();
    auto& p = s->params();
    for (int l = 0; l < kNumLayers; ++l) {
        p.setLayer(l, On, l == 0 ? 1.f : 0.f);
        p.setLayer(l, Send1, 0.f);
        p.setLayer(l, Send2, 0.f);
        p.setLayer(l, Volume, 0.f);
    }
    s->prepare(SR, block);
    return s;
}

struct Script {
    struct Ev { double t; uint8_t st, d1, d2; };
    std::vector<Ev> evs;
    Script& on(double t, int note, int vel = 100, int ch = 1) { evs.push_back({ t, uint8_t(0x90 | (ch - 1)), uint8_t(note), uint8_t(vel) }); return *this; }
    Script& off(double t, int note, int ch = 1) { evs.push_back({ t, uint8_t(0x80 | (ch - 1)), uint8_t(note), 0 }); return *this; }
    Script& cc(double t, int num, int val, int ch = 1) { evs.push_back({ t, uint8_t(0xB0 | (ch - 1)), uint8_t(num), uint8_t(val) }); return *this; }
    Script& bend(double t, int value14, int ch = 1) { evs.push_back({ t, uint8_t(0xE0 | (ch - 1)), uint8_t(value14 & 127), uint8_t(value14 >> 7) }); return *this; }
};

// Renders `seconds` of audio, playing the script. Returns left and right.
inline void play(blenda::engine::Synth& s, const Script& sc, double seconds, std::vector<float>& L, std::vector<float>& R,
                 int block = 256, double tempo = 120.0, bool guardProcess = false) {
    const int n = int(seconds * SR);
    L.assign(size_t(n), 0.f);
    R.assign(size_t(n), 0.f);
    std::vector<blenda::engine::MidiEvent> ev;
    ev.reserve(sc.evs.size() + 1);
    size_t k = 0;
    auto sorted = sc.evs;
    std::stable_sort(sorted.begin(), sorted.end(), [](auto& a, auto& b) { return a.t < b.t; });
    for (int pos = 0; pos < n; pos += block) {
        const int m = std::min(block, n - pos);
        ev.clear();
        while (k < sorted.size() && int(sorted[k].t * SR) < pos + m) {
            ev.push_back({ std::max(0, int(sorted[k].t * SR) - pos), sorted[k].st, sorted[k].d1, sorted[k].d2 });
            ++k;
        }
        if (guardProcess) {   // only the audio call is checked for heap use
            AllocationGuard g;
            s.process(L.data() + pos, R.data() + pos, m, ev.data(), int(ev.size()), tempo);
        } else {
            s.process(L.data() + pos, R.data() + pos, m, ev.data(), int(ev.size()), tempo);
        }
    }
}

} // namespace bt

// Pitch audit: plays every preset note by note and measures the pitch that comes out (YIN), to find sounds that
// are out of tune (median cents off) or slide (pitch moving during the note). Usage:
//   blenda_pitch_audit <library dir> <preset.json>...   -> one line per preset
#include "blenda/engine/Preset.h"
#include "blenda/engine/SampleBank.h"
#include "blenda/engine/Synth.h"
#include "blenda/params/Params.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

using namespace blenda;

// YIN pitch (Hz) of x[0..n), 0 if no clear pitch
static double yin(const float* x, int n, double sr, double fmin, double fmax, double& clarity) {
    const int tmin = int(sr / fmax), tmax = std::min(int(sr / fmin), n / 2);
    std::vector<double> d(size_t(tmax + 2), 0.0);
    const int W = n - tmax - 1;
    for (int t = 1; t <= tmax; ++t) {
        double s = 0;
        for (int i = 0; i < W; ++i) { const double e = x[i] - x[i + t]; s += e * e; }
        d[size_t(t)] = s;
    }
    double run = 0;
    std::vector<double> c(d.size(), 1.0);
    for (int t = 1; t <= tmax; ++t) { run += d[size_t(t)]; c[size_t(t)] = run > 0 ? d[size_t(t)] * t / run : 1.0; }
    int best = -1;
    for (int t = tmin; t <= tmax; ++t)
        if (c[size_t(t)] < 0.15) { while (t + 1 <= tmax && c[size_t(t + 1)] < c[size_t(t)]) ++t; best = t; break; }
    if (best < 0) {   // no clear dip: the global minimum, marked unclear
        best = tmin;
        for (int t = tmin; t <= tmax; ++t) if (c[size_t(t)] < c[size_t(best)]) best = t;
    }
    clarity = 1.0 - c[size_t(best)];
    if (best <= 1 || best >= tmax) return 0;
    const double a = c[size_t(best - 1)], b = c[size_t(best)], cc = c[size_t(best + 1)];
    const double den = a - 2 * b + cc;
    const double off = std::abs(den) > 1e-12 ? 0.5 * (a - cc) / den : 0.0;
    return sr / (best + off);
}

int main(int argc, char** argv) {
    if (argc < 3) { std::fprintf(stderr, "usage: %s library preset.json...\n", argv[0]); return 2; }
    engine::SampleBank bank;
    bank.scanLibrary(argv[1]);
    const double sr = 48000;
    for (int a = 2; a < argc; ++a) {
        engine::Synth synth;
        synth.setSampleBank(&bank);
        engine::Preset pr;
        std::string err;
        if (!pr.load(argv[a], &err)) { std::printf("ERR %s %s\n", argv[a], err.c_str()); continue; }
        pr.apply(synth, &bank, nullptr);
        engine::loadInstrumentsInUse(synth, bank);
        synth.prepare(sr, 256);
        std::string worst;
        double worstMed = 0, worstSlide = 0;
        int measured = 0;
        for (int note : { 48, 57, 60, 69, 72 }) {
            synth.reset();
            const int total = int(1.6 * sr);
            std::vector<float> L(static_cast<size_t>(total)), R(static_cast<size_t>(total));
            std::vector<engine::MidiEvent> ev;
            for (int pos = 0; pos < total; pos += 256) {
                const int m = std::min(256, total - pos);
                ev.clear();
                if (pos == 0) ev.push_back({ 0, 0x90, uint8_t(note), 100 });
                if (pos <= int(1.4 * sr) && int(1.4 * sr) < pos + m) ev.push_back({ int(1.4 * sr) - pos, 0x80, uint8_t(note), 0 });
                synth.process(L.data() + pos, R.data() + pos, m, ev.data(), int(ev.size()), 0.0);
            }
            const double want = 440.0 * std::pow(2.0, (note - 69) / 12.0);
            std::vector<double> cents;
            for (double t = 0.15; t < 1.3; t += 0.04) {
                const int s0 = int(t * sr), n = 4096;
                std::vector<float> mono(static_cast<size_t>(n));
                double e = 0;
                for (int i = 0; i < n; ++i) { mono[size_t(i)] = 0.5f * (L[size_t(s0 + i)] + R[size_t(s0 + i)]); e += mono[size_t(i)] * mono[size_t(i)]; }
                if (e / n < 1e-7) continue;
                double clarity = 0;
                const double f = yin(mono.data(), n, sr, want / 2.2, want * 2.2, clarity);
                if (f <= 0 || clarity < 0.85) continue;
                double c = 1200.0 * std::log2(f / want);
                // octave errors of the detector are not tuning errors
                while (c > 600) c -= 1200;
                while (c < -600) c += 1200;
                cents.push_back(c);
            }
            if (cents.size() < 8) continue;
            ++measured;
            auto sorted = cents;
            std::sort(sorted.begin(), sorted.end());
            const double med = sorted[sorted.size() / 2];
            const double slide = sorted[sorted.size() * 9 / 10] - sorted[sorted.size() / 10];   // 10-90% spread
            if (std::abs(med) > std::abs(worstMed)) worstMed = med;
            if (slide > worstSlide) { worstSlide = slide; worst = std::to_string(note); }
        }
        std::printf("%-60s notes %d  worst offset %+7.1f c  worst slide %6.1f c (note %s)\n",
                    std::string(argv[a]).substr(std::string(argv[a]).find("Presets/") + 8).c_str(), measured, worstMed, worstSlide, worst.c_str());
        std::fflush(stdout);
    }
}

// SPDX-License-Identifier: AGPL-3.0-or-later
// Blenda - Copyright (C) 2026 the Blenda authors (see AUTHORS).
// Free software under the GNU Affero General Public License v3 or later; see LICENSE.
#include "blenda/engine/Engines.h"

#include "blenda/dsp/Filters.h"
#include "blenda/dsp/Math.h"
#include "blenda/dsp/Oscillators.h"
#include "blenda/engine/Voice.h"

#include <array>
#include <mutex>

namespace blenda::engine {

using namespace params;
using dsp::kPi;
using dsp::kTwoPi;

// ================================================================== names and defaults
namespace {
const char* const kNames[kNumEngines][8] = {
    { "", "", "", "", "", "", "", "" },
    { "Start", "Tone", "Width", "Loop", "Reverse", "Key Track", "Vel Tone", "Vel Blend" },
    { "Position", "Spray", "Grain Size", "Density", "Pitch Spray", "Scan", "Spread", "Reverse" },
    { "Brightness", "Decay", "Damping", "Pick Pos", "Body", "Detune", "Pick Hard", "Mute" },
    { "Model", "Hardness", "Decay", "Damping", "Stretch", "Strike Pos", "Spread", "Noise" },
    { "Algorithm", "Ratio A", "Index A", "Ratio B", "Index B", "Feedback", "Mod Decay", "Detune" },
    { "16'", "5 1/3'", "8'", "4'", "2 2/3'", "2'", "1 3/5'", "1'" },
    { "Vowel", "Breath", "Singers", "Spread", "Humanize", "Voice Type", "Brightness", "Vowel Move" },
};
const float kDefaults[kNumEngines][8] = {
    { 50, 50, 50, 50, 50, 50, 50, 50 },
    { 0, 50, 50, 100, 0, 100, 50, 100 },
    { 30, 10, 35, 50, 5, 50, 50, 0 },
    { 60, 55, 45, 22, 40, 20, 50, 60 },
    { 0, 50, 50, 50, 50, 22, 40, 10 },
    { 2, 6, 30, 50, 20, 0, 40, 10 },
    { 100, 100, 100, 0, 0, 0, 0, 0 },
    { 0, 15, 60, 40, 40, 50, 50, 20 },
};

// ------------------------------------------------------------------ fast sine (table, linear interpolation)
struct SineTable {
    static constexpr int N = 4096;
    float t[N + 1];
    SineTable() noexcept { for (int i = 0; i <= N; ++i) t[i] = std::sin(kTwoPi * float(i) / float(N)); }
};
const SineTable& sineTable() noexcept { static const SineTable s; return s; }
inline float fsin(float cycles) noexcept {   // sin(2 pi x) for any x
    const SineTable& s = sineTable();
    cycles -= std::floor(cycles);
    const float p = cycles * float(SineTable::N);
    const int i = int(p);
    const float f = p - float(i);
    return s.t[i] + (s.t[i + 1] - s.t[i]) * f;
}

template <typename T> inline float smp(T v) noexcept { return float(v); }
template <> inline float smp<int16_t>(int16_t v) noexcept { return float(v) * (1.f / 32768.f); }

template <typename T>
inline float hermite(const T* d, double pos) noexcept {
    const int i = int(pos);
    const float f = float(pos - double(i));
    const float xm1 = smp(d[i - 1]), x0 = smp(d[i]), x1 = smp(d[i + 1]), x2 = smp(d[i + 2]);
    const float c1 = 0.5f * (x1 - xm1), c2 = xm1 - 2.5f * x0 + 2.f * x1 - 0.5f * x2,
                c3 = 0.5f * (x2 - xm1) + 1.5f * (x0 - x1);
    return ((c3 * f + c2) * f + c1) * f + x0;
}

// Constant-peak (0 dB) band-pass biquad, transposed direct form II.
struct Bpf {
    float b0 = 0, a1 = 0, a2 = 0, z1 = 0, z2 = 0;
    void set(float f, float bw, float sr) noexcept {
        f = std::clamp(f, 20.f, sr * 0.45f);
        const float w = kTwoPi * f / sr, q = std::max(0.5f, f / std::max(10.f, bw));
        const float al = std::sin(w) / (2.f * q), a0 = 1.f + al;
        b0 = al / a0; a1 = -2.f * std::cos(w) / a0; a2 = (1.f - al) / a0;
    }
    float process(float x) noexcept {
        const float y = b0 * x + z1;
        z1 = -a1 * y + z2;
        z2 = -b0 * x - a2 * y;
        return y;
    }
    void reset() noexcept { z1 = z2 = 0; }
};

// ------------------------------------------------------------------ granular source tables
struct GrainTable {
    const char* name;
    std::vector<float> L, R;   // padded like sample zones (1 before, 3 after)
    float rootHz = 261.63f, sr = 48000.f;
    int frames() const noexcept { return int(L.size()) - 4; }
};

std::vector<GrainTable> buildGrainTables() {
    const float sr = 48000.f, root = 261.63f;
    const int n = int(sr * 4.f);
    std::vector<GrainTable> out;
    auto finish = [&](const char* name, std::vector<float> l, std::vector<float> r) {
        float pk = 1e-6f;
        for (size_t i = 0; i < l.size(); ++i) pk = std::max(pk, std::max(std::fabs(l[i]), std::fabs(r[i])));
        GrainTable t;
        t.name = name;
        t.L.assign(size_t(n) + 4, 0.f);
        t.R.assign(size_t(n) + 4, 0.f);
        for (int i = 0; i < n; ++i) { t.L[size_t(i + 1)] = l[size_t(i)] * 0.7f / pk; t.R[size_t(i + 1)] = r[size_t(i)] * 0.7f / pk; }
        t.rootHz = root;
        t.sr = sr;
        out.push_back(std::move(t));
    };
    dsp::Random rng(1234);
    std::vector<float> l(static_cast<size_t>(n)), r(static_cast<size_t>(n));
    // 0 Glass: slightly inharmonic partials, each beating slowly
    {
        const float ratios[] = { 1.f, 2.005f, 3.f, 4.21f, 5.43f, 6.8f, 8.1f };
        for (int i = 0; i < n; ++i) {
            const float t = float(i) / sr;
            float a = 0, b = 0;
            for (int k = 0; k < 7; ++k) {
                const float amp = 1.f / float(k + 1) * (0.6f + 0.4f * std::sin(kTwoPi * (0.13f + 0.07f * float(k)) * t + float(k)));
                a += amp * std::sin(kTwoPi * root * ratios[k] * t);
                b += amp * std::sin(kTwoPi * root * ratios[k] * 1.0007f * t + 0.5f * float(k));
            }
            l[size_t(i)] = a; r[size_t(i)] = b;
        }
        finish("Glass", l, r);
    }
    // 1 Breath Choir: three detuned saws through moving "ah" -> "oh" formants, plus breath
    {
        dsp::Oscillator o[6];
        Bpf fl[3], fr[3];
        const float fa[3] = { 700, 1150, 2800 }, fo[3] = { 430, 820, 2700 }, bw[3] = { 90, 110, 160 };
        for (int i = 0; i < n; ++i) {
            const float t = float(i) / float(n);
            if (i % 64 == 0)
                for (int k = 0; k < 3; ++k) {
                    const float f = fa[k] + (fo[k] - fa[k]) * (0.5f - 0.5f * std::cos(kTwoPi * t));
                    fl[k].set(f, bw[k], sr); fr[k].set(f * 1.02f, bw[k], sr);
                }
            bool w;
            float a = 0, b = 0;
            for (int k = 0; k < 3; ++k) {
                const float det = 1.f + 0.004f * float(k - 1);
                a += o[k].process(dsp::Wave::Saw, root * det / sr, 0.5f, w);
                b += o[k + 3].process(dsp::Wave::Saw, root * det * 1.002f / sr, 0.5f, w);
            }
            a += rng.bi() * 0.3f; b += rng.bi() * 0.3f;
            float ya = 0, yb = 0;
            for (int k = 0; k < 3; ++k) { const float g = k == 0 ? 1.f : k == 1 ? 0.6f : 0.25f; ya += g * fl[k].process(a); yb += g * fr[k].process(b); }
            l[size_t(i)] = ya; r[size_t(i)] = yb;
        }
        finish("Breath Choir", l, r);
    }
    // 2 Bowed: four detuned saws with vibrato, softened
    {
        dsp::Oscillator o[8];
        float lpa = 0, lpb = 0;
        for (int i = 0; i < n; ++i) {
            const float t = float(i) / sr;
            bool w;
            float a = 0, b = 0;
            for (int k = 0; k < 4; ++k) {
                const float vib = 1.f + 0.003f * std::sin(kTwoPi * (5.1f + 0.3f * float(k)) * t + float(k));
                a += o[k].process(dsp::Wave::Saw, root * vib * (1.f + 0.003f * float(k - 2)) / sr, 0.5f, w);
                b += o[k + 4].process(dsp::Wave::Saw, root * vib * (1.f + 0.003f * float(k - 1)) / sr, 0.5f, w);
            }
            lpa += (a - lpa) * 0.18f; lpb += (b - lpb) * 0.18f;
            const float sw = 0.5f + 0.5f * std::sin(kTwoPi * 0.25f * t);
            l[size_t(i)] = lpa * (0.6f + 0.4f * sw); r[size_t(i)] = lpb * (0.6f + 0.4f * (1.f - sw));
        }
        finish("Bowed", l, r);
    }
    // 3 Metal: FM with a sweeping index
    for (int i = 0; i < n; ++i) {
        const float t = float(i) / sr, idx = 4.f * (1.f - float(i) / float(n)) + 0.3f;
        l[size_t(i)] = std::sin(kTwoPi * root * t + idx * std::sin(kTwoPi * root * 3.5f * t));
        r[size_t(i)] = std::sin(kTwoPi * root * 1.001f * t + idx * std::sin(kTwoPi * root * 3.51f * t));
    }
    finish("Metal", l, r);
    // 4 Air: noise focused on the first six harmonics
    {
        Bpf bl[6], br[6];
        for (int k = 0; k < 6; ++k) { bl[k].set(root * float(k + 1), 8.f, sr); br[k].set(root * float(k + 1), 8.f, sr); }
        for (int i = 0; i < n; ++i) {
            const float a = rng.bi(), b = rng.bi();
            float ya = a * 0.04f, yb = b * 0.04f;
            for (int k = 0; k < 6; ++k) { ya += bl[k].process(a) / float(k + 1); yb += br[k].process(b) / float(k + 1); }
            l[size_t(i)] = ya; r[size_t(i)] = yb;
        }
        finish("Air", l, r);
    }
    // 5 Pulse Sweep: pulse width moving 10% -> 50% -> 10%
    {
        dsp::Oscillator oa, ob;
        float lpa = 0, lpb = 0;
        for (int i = 0; i < n; ++i) {
            const float t = float(i) / float(n), pw = 0.1f + 0.4f * std::sin(kPi * t);
            bool w;
            const float a = oa.process(dsp::Wave::Pulse, root / sr, pw, w), b = ob.process(dsp::Wave::Pulse, root * 1.003f / sr, pw, w);
            lpa += (a - lpa) * 0.25f; lpb += (b - lpb) * 0.25f;
            l[size_t(i)] = lpa; r[size_t(i)] = lpb;
        }
        finish("Pulse Sweep", l, r);
    }
    return out;
}

const std::vector<GrainTable>& grainTables() {
    static const std::vector<GrainTable> t = buildGrainTables();
    return t;
}

// ------------------------------------------------------------------ mallet models (measured mode ratios)
struct MalletModel {
    const char* name;
    int n;
    float ratio[10], amp[10], decay[10];   // decay: relative T60 per mode
    float t60Scale;                        // how ringing the material is
};
const MalletModel kMallets[] = {
    { "Marimba", 4, { 1.f, 3.99f, 9.14f, 15.0f }, { 1.f, .45f, .2f, .08f }, { 1.f, .45f, .22f, .12f }, 0.6f },
    { "Vibraphone", 4, { 1.f, 4.0f, 10.0f, 16.9f }, { 1.f, .3f, .12f, .05f }, { 1.f, .55f, .3f, .18f }, 2.5f },
    { "Glockenspiel", 5, { 1.f, 2.71f, 5.15f, 8.43f, 12.3f }, { 1.f, .55f, .35f, .2f, .1f }, { 1.f, .7f, .5f, .35f, .25f }, 1.8f },
    { "Kalimba", 3, { 1.f, 5.9f, 11.8f }, { 1.f, .3f, .1f }, { 1.f, .3f, .15f }, 0.9f },
    { "Tubular Bell", 6, { 1.f, 2.76f, 5.40f, 8.93f, 13.34f, 18.64f }, { .6f, 1.f, .7f, .45f, .25f, .12f }, { 1.f, .9f, .7f, .5f, .35f, .25f }, 3.5f },
    { "Church Bell", 9, { 0.5f, 1.f, 1.183f, 1.506f, 2.f, 2.514f, 2.662f, 3.011f, 4.166f },
      { .6f, 1.f, .8f, .5f, .7f, .35f, .3f, .25f, .15f }, { 1.6f, 1.f, .8f, .7f, .55f, .45f, .4f, .35f, .25f }, 4.f },
    { "Glass", 5, { 1.f, 2.32f, 4.25f, 6.63f, 9.38f }, { 1.f, .5f, .3f, .18f, .1f }, { 1.f, .8f, .6f, .45f, .35f }, 1.5f },
    { "Steel Pan", 6, { 1.f, 2.f, 3.f, 4.02f, 5.05f, 6.1f }, { 1.f, .7f, .45f, .25f, .15f, .08f }, { 1.f, .7f, .5f, .35f, .25f, .2f }, 1.2f },
};
constexpr int kNumMallets = int(sizeof(kMallets) / sizeof(kMallets[0]));

// ------------------------------------------------------------------ choir formants (Hz, dB, bandwidth Hz)
struct Vowel { float f[5], db[5], bw[5]; };
// [voice type: bass, tenor, alto, soprano][vowel: a, e, i, o, u]
const Vowel kVowels[4][5] = {
    { { { 600, 1040, 2250, 2450, 2750 }, { 0, -7, -9, -9, -20 }, { 60, 70, 110, 120, 130 } },
      { { 400, 1620, 2400, 2800, 3100 }, { 0, -12, -9, -12, -18 }, { 40, 80, 100, 120, 120 } },
      { { 250, 1750, 2600, 3050, 3340 }, { 0, -30, -16, -22, -28 }, { 60, 90, 100, 120, 120 } },
      { { 400, 750, 2400, 2600, 2900 }, { 0, -11, -21, -20, -40 }, { 40, 80, 100, 120, 120 } },
      { { 350, 600, 2400, 2675, 2950 }, { 0, -20, -32, -28, -36 }, { 40, 80, 100, 120, 120 } } },
    { { { 650, 1080, 2650, 2900, 3250 }, { 0, -6, -7, -8, -22 }, { 80, 90, 120, 130, 140 } },
      { { 400, 1700, 2600, 3200, 3580 }, { 0, -14, -12, -14, -20 }, { 70, 80, 100, 120, 120 } },
      { { 290, 1870, 2800, 3250, 3540 }, { 0, -15, -18, -20, -30 }, { 40, 90, 100, 120, 120 } },
      { { 400, 800, 2600, 2800, 3000 }, { 0, -10, -12, -12, -26 }, { 40, 80, 100, 120, 120 } },
      { { 350, 600, 2700, 2900, 3300 }, { 0, -20, -17, -14, -26 }, { 40, 60, 100, 120, 120 } } },
    { { { 800, 1150, 2800, 3500, 4950 }, { 0, -4, -20, -36, -60 }, { 80, 90, 120, 130, 140 } },
      { { 400, 1600, 2700, 3300, 4950 }, { 0, -24, -30, -35, -60 }, { 60, 80, 120, 150, 200 } },
      { { 350, 1700, 2700, 3700, 4950 }, { 0, -20, -30, -36, -60 }, { 50, 100, 120, 150, 200 } },
      { { 450, 800, 2830, 3500, 4950 }, { 0, -9, -16, -28, -55 }, { 70, 80, 100, 130, 135 } },
      { { 325, 700, 2530, 3500, 4950 }, { 0, -12, -30, -40, -64 }, { 50, 60, 170, 180, 200 } } },
    { { { 800, 1150, 2900, 3900, 4950 }, { 0, -6, -32, -20, -50 }, { 80, 90, 120, 130, 140 } },
      { { 350, 2000, 2800, 3600, 4950 }, { 0, -20, -15, -40, -56 }, { 60, 100, 120, 150, 200 } },
      { { 270, 2140, 2950, 3900, 4950 }, { 0, -12, -26, -26, -44 }, { 60, 90, 100, 120, 120 } },
      { { 450, 800, 2830, 3800, 4950 }, { 0, -11, -22, -22, -50 }, { 40, 80, 100, 120, 120 } },
      { { 325, 700, 2700, 3800, 4950 }, { 0, -16, -35, -40, -60 }, { 50, 60, 170, 180, 200 } } },
};

const float kFmRatios[] = { 0.5f, 1.f, 1.5f, 2.f, 2.5f, 3.f, 3.5f, 4.f, 5.f, 6.f, 7.f, 8.f, 9.f, 10.f, 11.f, 12.f, 14.f };
constexpr int kNumFmRatios = int(sizeof(kFmRatios) / sizeof(kFmRatios[0]));
const float kOrganRatios[8] = { 0.5f, 1.5f, 1.f, 2.f, 3.f, 4.f, 5.f, 8.f };
} // namespace

const char* engineControlName(int engine, int control) noexcept {
    if (engine < 0 || engine >= kNumEngines || control < 0 || control > 7) return "";
    return kNames[engine][control];
}
void engineDefaults(int engine, float out[8]) noexcept {
    for (int k = 0; k < 8; ++k) out[k] = kDefaults[std::clamp(engine, 0, kNumEngines - 1)][k];
}
int numGrainTables() noexcept { return int(grainTables().size()); }
const char* grainTableName(int i) noexcept { return i >= 0 && i < numGrainTables() ? grainTables()[size_t(i)].name : ""; }
int numMalletModels() noexcept { return kNumMallets; }
const char* malletModelName(int i) noexcept { return i >= 0 && i < kNumMallets ? kMallets[i].name : ""; }

// ================================================================== per-voice state
struct Engines::State {
    float hz = 261.6f;
    uint32_t t = 0;          // samples since start
    bool released = false;
    // ---- sample
    struct Play { const SampleZone* z = nullptr; double pos[Voice::kMaxUnison] = {}; double inc[Voice::kMaxUnison] = {}; float gain = 0.f; bool done = false; };
    Play play[2];
    Play old[2];             // a re-struck note: the previous sound, faded out over a few ms so it never clicks
    float oldGain = 0.f, oldAmp = 1.f;   // oldAmp: the voice's gain when it was re-struck
    bool oldLoop = true;
    bool loop = true, reverse = false;
    float tiltLpL = 0, tiltLpR = 0, tiltLo = 1, tiltHi = 1, sideGain = 1;
    // ---- granular
    struct Grain { bool on = false; double pos = 0, inc = 0; float age = 0, len = 1, gl = 0, gr = 0; };
    static constexpr int kGrains = 40;
    Grain grains[kGrains];
    float untilNext = 0, scan = 0, grainGain = 1;
    float gPos = 0.3f, gSpray = 0, gSize = 4800, gInterval = 960, gPitchSpray = 0, gScanRate = 0, gSpread = 0.5f, gRev = 0;
    const float* gL = nullptr; const float* gR = nullptr;      // built-in tables
    const int16_t* gLi = nullptr; const int16_t* gRi = nullptr; // sample instruments
    int gFrames = 0; float gRootHz = 261.6f, gSr = 48000.f;
    // ---- pluck
    float* str[2] = { nullptr, nullptr };
    int w = 0;
    float D[2] = { 100, 100 }, loopGain[2] = { 0.99f, 0.99f }, prev[2] = {}, wd = 0.9f;
    float bodyMix = 0, pickNoise = 0, pickNoiseDecay = 0.99f, hpPrev = 0;
    dsp::Svf body[2][3];
    // ---- mallet
    static constexpr int kModes = 10;
    int modes = 0, model = 0;
    float zr[kModes] = {}, zi[kModes] = {}, cr[kModes] = {}, ci[kModes] = {}, mAmp[kModes] = {}, mPanL[kModes] = {}, mPanR[kModes] = {};
    int strikeLen = 1, strikePos = 0;
    float strikeAmp = 0, noiseEnv = 0, noiseHp = 0, malletHz = 0;
    // ---- FM
    float ph[Voice::kMaxUnison][2][3] = {};
    float fbPrev[Voice::kMaxUnison][2][2] = {};
    float fmInc[Voice::kMaxUnison][2][3] = {};
    float iA = 0, iB = 0, fb = 0, lvlB = 0, modEnv = 1;
    int algo = 0;
    // ---- organ
    float oph[Voice::kMaxUnison][8] = {}, oinc[Voice::kMaxUnison][8] = {}, oamp[8] = {};
    int clickLeft = 0;
    // ---- choir
    static constexpr int kSingers = 6;
    dsp::Oscillator singer[kSingers];
    float sJit[kSingers] = {}, sJitT[kSingers] = {}, sVibPh[kSingers] = {}, sVibHz[kSingers] = {}, sDt[kSingers] = {},
          sPan[kSingers] = {}, sDet[kSingers] = {};
    int singers = 1;
    float srcLpL = 0, srcLpR = 0, srcCoef = 0.5f, breath = 0, vowelPh = 0, choirGain = 1;
    Bpf fL[5], fR[5];
    float fG[5] = {};
};

Engines::Engines() = default;
Engines::~Engines() = default;

void Engines::prepare(float sampleRate, int maxVoices) {
    sr_ = sampleRate;
    (void)sineTable();
    (void)grainTables();
    st_.assign(size_t(maxVoices), State {});
    // longest string: MIDI note 12 (16.35 Hz)
    stringLen_ = 1;
    while (float(stringLen_) < sampleRate / 16.f + 8.f) stringLen_ <<= 1;
    strings_.assign(size_t(maxVoices) * 2 * size_t(stringLen_), 0.f);
    for (int v = 0; v < maxVoices; ++v)
        for (int c = 0; c < 2; ++c) st_[size_t(v)].str[c] = strings_.data() + (size_t(v) * 2 + size_t(c)) * size_t(stringLen_);
}

// ================================================================== start / legato / release
void Engines::start(Voice& v, int engine, int note, float velocity, const LayerSnapshot& s) noexcept {
    if (v.slot() >= int(st_.size())) return;
    State& st = st_[size_t(v.slot())];
    auto E = [&](int k) { return s.v[E1 + k] * 0.01f; };
    st.t = 0;
    st.released = false;
    st.hz = dsp::noteToHz(float(note) + s[Transpose]);
    dsp::Random& rng = v.rng();
    const int vel127 = std::clamp(int(velocity * 127.f + 0.5f), 1, 127);
    switch (engine) {
    case kSample: {
        if (v.restruck() && st.play[0].z && !st.play[0].done && !st.reverse) {
            st.old[0] = st.play[0];
            st.old[1] = st.play[1];
            st.oldGain = 1.f;
            st.oldAmp = v.outGain();
            st.oldLoop = st.loop;
        } else {
            st.oldGain = 0.f;
        }
        st.play[0] = {};
        st.play[1] = {};
        st.loop = E(3) > 0.5f;
        st.reverse = E(4) > 0.5f;
        if (!v.restruck()) st.tiltLpL = st.tiltLpR = 0.f;   // re-struck: the tone filter keeps going (no step)
        if (!bank_) break;
        const int inst = s.i(Source);
        const SampleZone* a = bank_->pick(inst, note, vel127, rr_++);
        if (!a) break;
        st.play[0].z = a;
        st.play[0].gain = 1.f;
        // Smooth velocity: blend toward the neighbouring layer near the edges of this layer's range.
        const float blend = E(7);
        const float width = float(a->hiVel - a->loVel + 1), half = width * 0.5f;
        if (blend > 0.f && width > 1.f) {
            const float pos = float(vel127 - a->loVel) + 0.5f;
            const bool upper = pos > half;
            const int nv = upper ? a->hiVel + 1 : a->loVel - 1;
            if (nv >= 1 && nv <= 127) {
                const SampleZone* b = bank_->pick(inst, note, nv, rr_);
                if (b && b != a && (upper ? b->loVel > a->hiVel : b->hiVel < a->loVel)) {
                    const float edge = upper ? width - pos : pos;   // distance to the edge
                    const float wB = 0.5f * blend * std::max(0.f, 1.f - edge / half);
                    st.play[1].z = b;
                    st.play[1].gain = wB;
                    st.play[0].gain = 1.f - wB;
                }
            }
        }
        // forward: Start skips up to 250 ms of the attack. Reverse: plays back from a point 0.3 to 3.3 s
        // into the note (Start 100% to 0%), so the swell runs into the attack instead of a silent tail.
        const float startSec = st.reverse ? 0.3f + 3.f * (1.f - E(0)) : 0.25f * E(0) * E(0);
        for (auto& p : st.play) {
            if (!p.z) continue;
            p.gain *= dsp::dbToGain(p.z->gainDb);
            const double start = std::min(double(p.z->frames()) - 2.0, double(startSec * p.z->sampleRate));
            for (int u = 0; u < Voice::kMaxUnison; ++u) p.pos[u] = start;
        }
        break;
    }
    case kGranular: {
        for (auto& g : st.grains) g.on = false;
        st.untilNext = 0.f;
        st.scan = 0.f;
        const int src = s.i(Source);
        const auto& tabs = grainTables();
        st.gL = st.gR = nullptr;
        st.gLi = st.gRi = nullptr;
        if (src < int(tabs.size())) {
            const GrainTable& t = tabs[size_t(src)];
            st.gL = t.L.data() + 1; st.gR = t.R.data() + 1; st.gFrames = t.frames(); st.gRootHz = t.rootHz; st.gSr = t.sr;
        } else if (bank_) {
            if (const SampleZone* z = bank_->pick(src - int(tabs.size()), note, vel127, 0)) {
                st.gLi = z->left(); st.gRi = z->right(); st.gFrames = z->frames();
                st.gRootHz = dsp::noteToHz(float(z->root) - z->tuneCents * 0.01f); st.gSr = z->sampleRate;   // tune raises playback: the recording itself sits that much lower
            }
        }
        break;
    }
    case kPluck: {
        // excitation: filtered noise, brighter for harder playing, comb-filtered by the pick position
        const float bright = std::clamp(E(0) * (0.55f + 0.45f * velocity), 0.f, 1.f);
        const float coef = 0.02f + 0.98f * bright * bright;
        const float hard = E(6);
        const float det = E(5) * 6.f;   // cents between the two strings
        st.w = 0;
        for (int c = 0; c < 2; ++c) {
            float* b = st.str[c];
            std::fill(b, b + stringLen_, 0.f);
            const float hzc = st.hz * dsp::semitonesToRatio((c == 0 ? -0.5f : 0.5f) * det * 0.01f);
            const int len = std::clamp(int(sr_ / hzc), 2, stringLen_ - 4);
            float lp = 0.f, mean = 0.f;
            for (int i = 0; i < len; ++i) {
                const float x = rng.bi();
                lp += (x - lp) * coef;
                b[i] = lp + (x - lp) * hard * 0.15f;   // a hard pick keeps some raw edge
                mean += b[i];
            }
            mean /= float(len);
            const int P = std::max(1, int(float(len) * (0.04f + 0.46f * E(3))));
            for (int i = len - 1; i >= 0; --i) b[i] -= mean + (i >= P ? b[i - P] - mean : 0.f);
            float pk = 1e-6f;
            for (int i = 0; i < len; ++i) pk = std::max(pk, std::fabs(b[i]));
            for (int i = 0; i < len; ++i) b[i] *= 0.6f / pk;
            st.prev[c] = 0.f;
        }
        st.w = std::clamp(int(sr_ / st.hz), 2, stringLen_ - 4);
        st.pickNoise = 0.25f * hard * velocity;
        st.pickNoiseDecay = std::exp(-1.f / (0.004f * sr_));
        st.hpPrev = 0.f;
        for (auto& ch : st.body) for (auto& f : ch) f.reset();
        // body resonances of a wooden instrument (air ~100 Hz, top ~220 Hz, presence ~2.8 kHz)
        for (int c = 0; c < 2; ++c) {
            st.body[c][0].set(98.f * (c ? 1.04f : 1.f), 3.f, sr_);
            st.body[c][1].set(215.f * (c ? 0.97f : 1.f), 4.f, sr_);
            st.body[c][2].set(2800.f, 1.2f, sr_);
        }
        break;
    }
    case kMallet: {
        st.model = std::clamp(int(E(0) * float(kNumMallets)), 0, kNumMallets - 1);
        for (int k = 0; k < State::kModes; ++k) st.zr[k] = st.zi[k] = 0.f;
        const float hard = std::clamp(E(1) * (0.6f + 0.6f * velocity), 0.f, 1.f);
        st.strikeLen = std::max(1, int(sr_ * (0.00015f + 0.006f * (1.f - hard) * (1.f - hard))));
        st.strikePos = 0;
        st.strikeAmp = kPi / (2.f * float(st.strikeLen));   // half-sine pulse with unit area
        st.noiseEnv = E(7) * 0.4f * velocity;
        st.noiseHp = 0.f;
        st.malletHz = 0.f;   // forces mode coefficients to be computed in control()
        break;
    }
    case kFm: {
        for (int u = 0; u < Voice::kMaxUnison; ++u)
            for (int c = 0; c < 2; ++c) {
                for (int o = 0; o < 3; ++o) st.ph[u][c][o] = 0.f;
                st.fbPrev[u][c][0] = st.fbPrev[u][c][1] = 0.f;
            }
        st.modEnv = 1.f;
        break;
    }
    case kOrgan: {
        for (int u = 0; u < Voice::kMaxUnison; ++u)
            for (int k = 0; k < 8; ++k) st.oph[u][k] = rng.uni();   // free-running tonewheels
        st.clickLeft = int(0.003f * sr_);
        break;
    }
    case kChoir: {
        st.singers = 1 + int(E(2) * 5.f + 0.5f);
        for (int k = 0; k < State::kSingers; ++k) {
            st.singer[k].reset(rng.uni());
            st.sJit[k] = st.sJitT[k] = rng.bi();
            st.sVibPh[k] = rng.uni();
            st.sVibHz[k] = 4.8f + 1.2f * rng.uni();
            st.sDet[k] = st.singers == 1 ? 0.f : (float(k) / float(st.singers - 1)) * 2.f - 1.f;
            st.sPan[k] = st.singers == 1 ? 0.f : (k % 2 ? 1.f : -1.f) * (0.25f + 0.6f * float(k) / float(State::kSingers));
        }
        st.srcLpL = st.srcLpR = 0.f;
        for (auto& f : st.fL) f.reset();
        for (auto& f : st.fR) f.reset();
        st.vowelPh = rng.uni();
        st.choirGain = 3.1f / std::sqrt(float(st.singers));
        break;
    }
    default:
        break;
    }
}

void Engines::legato(Voice& v, int engine, int note, const LayerSnapshot& s) noexcept {
    (void)v; (void)engine; (void)note; (void)s;   // pitch follows the voice's glide through control()
}

void Engines::release(Voice& v, int) noexcept {
    if (v.slot() < int(st_.size())) st_[size_t(v.slot())].released = true;
}

void Engines::stop(Voice& v, int) noexcept {
    if (v.slot() >= int(st_.size())) return;
    State& st = st_[size_t(v.slot())];
    st.play[0].z = st.play[1].z = nullptr;
    st.gL = nullptr;
    st.gLi = nullptr;
}

// ================================================================== control rate
void Engines::control(Voice& v, int engine, float hz, const LayerSnapshot& s, float lfo) noexcept {
    if (v.slot() >= int(st_.size())) return;
    State& st = st_[size_t(v.slot())];
    auto E = [&](int k) { return s.v[E1 + k] * 0.01f; };
    const int uni = v.unison();
    const float ci = float(Voice::kControlInterval);
    st.hz = hz;
    switch (engine) {
    case kSample: {
        const float kt = E(5);
        for (auto& p : st.play) {
            if (!p.z) continue;
            // SFZ "tune" / "transpose" shift playback: tune=+20 plays 20 cents higher, so the recording sounds at
            // root - 20 cents and is sped up by that much more (was added the wrong way, doubling each correction)
            const float rootHz = dsp::noteToHz(float(p.z->root) - p.z->tuneCents * 0.01f);
            const float ratio = std::exp2(std::log2(hz / rootHz) * kt) * p.z->sampleRate / sr_;
            for (int u = 0; u < uni; ++u) p.inc[u] = double(ratio * v.uniRatio(u));
        }
        // tilt EQ around 1.2 kHz, opened up by velocity
        const float t = std::clamp((E(1) - 0.5f) * 2.f + E(6) * (v.velocity() - 0.75f) * 1.6f, -1.f, 1.f);
        st.tiltLo = 1.f - 0.25f * std::max(0.f, t);
        st.tiltHi = t >= 0.f ? 1.f + 1.5f * t : 1.f + t;
        st.sideGain = E(2) * 2.f;
        break;
    }
    case kGranular: {
        st.gPos = E(0);
        st.gSpray = E(1) * E(1) * 0.5f;
        st.gSize = 0.01f * std::pow(50.f, E(2)) * sr_;           // 10 .. 500 ms
        const float density = 2.f * std::pow(50.f, E(3));          // 2 .. 100 grains per second
        st.gInterval = sr_ / density;
        st.gPitchSpray = E(4) * E(4) * 100.f;                      // cents
        st.gScanRate = (E(5) - 0.5f) * 2.f * 0.1f;                 // source lengths per second
        st.gSpread = E(6);
        st.gRev = E(7);
        // overlapping grains add up: keep the level steady whatever the density and size
        const float overlap = st.gSize / st.gInterval;
        st.grainGain = 1.f / std::sqrt(std::max(1.f, overlap * 0.5f));
        break;
    }
    case kPluck: {
        st.wd = 1.f - 0.45f * E(2);
        float t60 = 0.3f * std::pow(60.f, E(1));
        if (st.released) t60 = std::exp(std::log(t60) * (1.f - E(7)) + std::log(0.04f) * E(7));
        const float det = E(5) * 6.f;
        for (int c = 0; c < 2; ++c) {
            const float hzc = hz * dsp::semitonesToRatio((c == 0 ? -0.5f : 0.5f) * det * 0.01f);
            st.D[c] = std::clamp(sr_ / hzc - (1.f - st.wd), 2.f, float(stringLen_ - 4));
            st.loopGain[c] = std::pow(10.f, -3.f / (t60 * hzc));
        }
        st.bodyMix = E(4);
        break;
    }
    case kMallet: {
        if (std::fabs(hz - st.malletHz) > st.malletHz * 1e-4f) {
            st.malletHz = hz;
            const MalletModel& m = kMallets[st.model];
            const float t60 = 0.15f * std::pow(80.f, E(2)) * m.t60Scale;
            const float stretch = 1.f + (E(4) - 0.5f) * 0.3f;
            const float pos = 0.04f + 0.46f * E(5);
            st.modes = 0;
            for (int k = 0; k < m.n && st.modes < State::kModes; ++k) {
                const float f = hz * std::pow(m.ratio[k], stretch);
                if (f > sr_ * 0.45f || f < 20.f) continue;
                const float w = kTwoPi * f / sr_;
                const float tk = t60 * std::pow(m.decay[k], 0.5f + 2.f * E(3));
                const float r = std::exp(-6.9078f / (tk * sr_));
                const int j = st.modes++;
                st.cr[j] = r * std::cos(w);
                st.ci[j] = r * std::sin(w);
                // strike position shapes the mode amplitudes; the lowest mode is always present
                const float shape = k == 0 ? 1.f : 0.35f + 0.65f * std::fabs(std::sin(kPi * float(k + 1) * pos));
                st.mAmp[j] = m.amp[k] * shape * 1.3f;
                const float pan = (k % 2 ? 1.f : -1.f) * E(6) * std::min(1.f, 0.3f * float(k));
                st.mPanL[j] = std::sqrt(0.5f * (1.f - pan)) * 1.414f;
                st.mPanR[j] = std::sqrt(0.5f * (1.f + pan)) * 1.414f;
            }
        }
        break;
    }
    case kFm: {
        st.algo = std::clamp(int(E(0) * 6.f), 0, 5);
        const float rA = kFmRatios[std::clamp(int(E(1) * float(kNumFmRatios - 1) + 0.5f), 0, kNumFmRatios - 1)];
        const float rB = kFmRatios[std::clamp(int(E(3) * float(kNumFmRatios - 1) + 0.5f), 0, kNumFmRatios - 1)];
        // modulation envelope: decays to 15% (tine and bell attacks), E7 = 100 holds it
        const float tau = 0.02f * std::pow(200.f, E(6));
        if (E(6) < 0.995f) st.modEnv = 0.15f + (st.modEnv - 0.15f) * std::exp(-ci / (tau * sr_));
        const float velScale = 0.35f + 0.65f * v.velocity();
        st.iA = E(2) * E(2) * 12.f * st.modEnv * velScale / kTwoPi;   // in cycles
        st.iB = E(4) * E(4) * 12.f * st.modEnv * velScale / kTwoPi;
        st.lvlB = E(4);
        st.fb = E(5) * 1.4f / kTwoPi;
        const float det = E(7) * 8.f;   // cents between left and right
        for (int u = 0; u < uni; ++u)
            for (int c = 0; c < 2; ++c) {
                const float f = hz * v.uniRatio(u) * dsp::semitonesToRatio((c ? 0.5f : -0.5f) * det * 0.01f) / sr_;
                st.fmInc[u][c][0] = f * rA;
                st.fmInc[u][c][1] = f * rB;
                st.fmInc[u][c][2] = f;
            }
        break;
    }
    case kOrgan: {
        for (int k = 0; k < 8; ++k) {
            const float d = E(k) * 8.f;   // drawbar position 0..8, about 3 dB per step
            st.oamp[k] = d < 0.05f ? 0.f : std::pow(10.f, (d - 8.f) * 3.f / 20.f);
        }
        for (int u = 0; u < uni; ++u)
            for (int k = 0; k < 8; ++k) {
                float f = hz * kOrganRatios[k] * v.uniRatio(u);
                while (f > 6000.f) f *= 0.5f;   // tonewheel foldback at the top of the keyboard
                st.oinc[u][k] = f / sr_;
            }
        break;
    }
    case kChoir: {
        const float hum = E(4);
        for (int k = 0; k < st.singers; ++k) {
            st.sJit[k] += (st.sJitT[k] - st.sJit[k]) * 0.01f;
            if (v.rng().uni() < 0.01f) st.sJitT[k] = v.rng().bi();
            st.sVibPh[k] += st.sVibHz[k] * ci / sr_;
            if (st.sVibPh[k] >= 1.f) st.sVibPh[k] -= 1.f;
            const float cents = st.sDet[k] * E(3) * 22.f + st.sJit[k] * hum * 12.f + fsin(st.sVibPh[k]) * hum * 28.f;
            st.sDt[k] = std::min(0.45f, hz * dsp::semitonesToRatio(cents * 0.01f) / sr_);
        }
        const float fc = 900.f * std::pow(14.f, E(6));
        st.srcCoef = 1.f - std::exp(-kTwoPi * fc / sr_);
        st.breath = E(1);
        st.vowelPh += 0.17f * ci / sr_;
        if (st.vowelPh >= 1.f) st.vowelPh -= 1.f;
        const float vowel = std::clamp(E(0) * 4.f + E(7) * 1.2f * fsin(st.vowelPh) + 0.15f * lfo * E(7), 0.f, 4.f);
        const float type = E(5) * 3.f;
        const int v0 = std::min(3, int(vowel)), t0 = std::min(2, int(type));
        const float vf = vowel - float(v0), tf = type - float(t0);
        for (int f = 0; f < 5; ++f) {
            auto at = [&](int ty, int vo, int which) {
                const Vowel& x = kVowels[ty][vo];
                return which == 0 ? x.f[f] : which == 1 ? x.db[f] : x.bw[f];
            };
            float val[3];
            for (int w = 0; w < 3; ++w) {
                const float a = at(t0, v0, w) + (at(t0, v0 + 1, w) - at(t0, v0, w)) * vf;
                const float b = at(t0 + 1, v0, w) + (at(t0 + 1, v0 + 1, w) - at(t0 + 1, v0, w)) * vf;
                val[w] = a + (b - a) * tf;
            }
            st.fL[f].set(val[0], val[2], sr_);
            st.fR[f].set(val[0] * 1.015f, val[2], sr_);
            st.fG[f] = dsp::dbToGain(val[1]);
        }
        break;
    }
    default:
        break;
    }
}

// ================================================================== audio rate
void Engines::render(Voice& v, int engine, float& outL, float& outR) noexcept {
    if (v.slot() >= int(st_.size())) return;
    State& st = st_[size_t(v.slot())];
    dsp::Random& rng = v.rng();
    const int uni = v.unison();
    float l = 0.f, r = 0.f;
    ++st.t;
    switch (engine) {
    case kSample: {
        const float un = 1.f / std::sqrt(float(uni)) * (uni > 1 ? 1.414f : 1.f);
        if (st.oldGain > 0.f) {   // the re-struck note's previous sound, fading out (5 ms)
            // the voice's gain changes for the new note (envelope, velocity): keep the old sound at the level it had
            const float keep = std::min(8.f, st.oldAmp / std::max(v.outGain(), 1e-4f));
            for (auto& p : st.old) {
                if (!p.z || p.done || p.gain <= 0.f) continue;
                const SampleZone& z = *p.z;
                const bool looping = st.oldLoop && z.looped();
                const double end = looping ? double(z.loopEnd) + 2.0 : double(z.frames()) - 1.0;
                for (int u = 0; u < uni; ++u) {
                    double& pos = p.pos[u];
                    if (pos < 0.0 || pos >= end) continue;
                    const float pl = uni > 1 ? v.panL(u) : 0.7071f, pr = uni > 1 ? v.panR(u) : 0.7071f;
                    const float g = p.gain * st.oldGain * keep * un * 1.414f;
                    l += hermite(z.left(), pos) * g * pl;
                    r += hermite(z.right(), pos) * g * pr;
                    pos += p.inc[u];
                    if (looping && pos >= double(z.loopEnd) + 1.0) pos -= double(z.loopEnd + 1 - z.loopStart);
                }
            }
            st.oldGain -= 1.f / (0.005f * sr_);
        }
        for (auto& p : st.play) {
            if (!p.z || p.done || p.gain <= 0.f) continue;
            const SampleZone& z = *p.z;
            const int16_t* dl = z.left();
            const int16_t* dr = z.right();
            const bool looping = st.loop && z.looped() && !st.reverse;
            const double end = looping ? double(z.loopEnd) + 2.0 : double(z.frames()) - 1.0;
            bool alive = false;
            for (int u = 0; u < uni; ++u) {
                double& pos = p.pos[u];
                if (pos < 0.0 || pos >= end) continue;
                alive = true;
                const float a = hermite(dl, pos), b = hermite(dr, pos);
                const float pl = uni > 1 ? v.panL(u) : 0.7071f, pr = uni > 1 ? v.panR(u) : 0.7071f;
                l += a * p.gain * pl * un * 1.414f;
                r += b * p.gain * pr * un * 1.414f;
                pos += st.reverse ? -p.inc[u] : p.inc[u];
                if (looping && pos >= double(z.loopEnd) + 1.0) pos -= double(z.loopEnd + 1 - z.loopStart);
            }
            if (!alive) p.done = true;
        }
        // tilt and width
        st.tiltLpL += (l - st.tiltLpL) * 0.145f;
        st.tiltLpR += (r - st.tiltLpR) * 0.145f;
        l = st.tiltLpL * st.tiltLo + (l - st.tiltLpL) * st.tiltHi;
        r = st.tiltLpR * st.tiltLo + (r - st.tiltLpR) * st.tiltHi;
        const float m = 0.5f * (l + r), sd = 0.5f * (l - r) * st.sideGain;
        l = m + sd;
        r = m - sd;
        break;
    }
    case kGranular: {
        if ((!st.gL && !st.gLi) || st.gFrames < 16) break;
        const float n = float(st.gFrames);
        st.scan += st.gScanRate / sr_;
        if (st.scan > 1.f) st.scan -= 1.f;
        if (st.scan < -1.f) st.scan += 1.f;
        if (--st.untilNext <= 0.f) {
            st.untilNext = st.gInterval * (0.75f + 0.5f * rng.uni());
            for (auto& g : st.grains) {
                if (g.on) continue;
                float pos = st.gPos + st.scan + st.gSpray * rng.bi();
                pos -= std::floor(pos);
                g.on = true;
                g.age = 0.f;
                g.len = std::max(16.f, st.gSize * (0.85f + 0.3f * rng.uni()));
                const int u = int(rng.uni() * float(uni)) % std::max(1, uni);
                const float cents = st.gPitchSpray * rng.bi();
                g.inc = double(st.hz / st.gRootHz * st.gSr / sr_ * v.uniRatio(u) * dsp::semitonesToRatio(cents * 0.01f));
                if (rng.uni() < st.gRev) g.inc = -g.inc;
                g.pos = double(pos * (n - 4.f));
                const float pan = rng.bi() * st.gSpread;
                g.gl = std::sqrt(0.5f * (1.f - pan));
                g.gr = std::sqrt(0.5f * (1.f + pan));
                break;
            }
        }
        const double span = double(st.gFrames) - 4.0;
        for (auto& g : st.grains) {
            if (!g.on) continue;
            const float ph = g.age / g.len;
            const float win = fsin(ph * 0.5f);   // sine window: sin(pi * phase)
            const float w2 = win * win;
            if (g.pos < 0.0) g.pos += span;
            if (g.pos >= span) g.pos -= span;
            if (st.gL) {
                l += hermite(st.gL, g.pos) * w2 * g.gl;
                r += hermite(st.gR, g.pos) * w2 * g.gr;
            } else {
                l += hermite(st.gLi, g.pos) * w2 * g.gl;
                r += hermite(st.gRi, g.pos) * w2 * g.gr;
            }
            g.pos += g.inc;
            g.age += 1.f;
            if (g.age >= g.len) g.on = false;
        }
        l *= st.grainGain * 1.414f;
        r *= st.grainGain * 1.414f;
        break;
    }
    case kPluck: {
        const int mask = stringLen_ - 1;
        float y[2];
        for (int c = 0; c < 2; ++c) {
            float* b = st.str[c];
            const float rp = float(st.w) - st.D[c];
            const int i0 = int(std::floor(rp));
            const float f = rp - float(i0);
            const float a0 = b[i0 & mask], a1 = b[(i0 + 1) & mask];
            const float x = a0 + (a1 - a0) * f;
            const float filt = st.wd * x + (1.f - st.wd) * st.prev[c];
            st.prev[c] = x;
            b[st.w & mask] = filt * st.loopGain[c];
            y[c] = x;
        }
        ++st.w;
        if (st.w >= (1 << 30)) st.w &= mask;
        // pick noise: a short high-passed click
        float click = 0.f;
        if (st.pickNoise > 1e-5f) {
            const float n = rng.bi();
            click = (n - st.hpPrev) * st.pickNoise;
            st.hpPrev = n;
            st.pickNoise *= st.pickNoiseDecay;
        }
        for (int c = 0; c < 2; ++c) {
            float x = y[c] + click;
            if (st.bodyMix > 0.f) {
                // band-pass peaks are Q high: weights keep the body near unity gain
                const float bd = st.body[c][0].process(x, dsp::SvfMode::BandPass) * 0.55f
                               + st.body[c][1].process(x, dsp::SvfMode::BandPass) * 0.3f
                               + st.body[c][2].process(x, dsp::SvfMode::BandPass) * 0.45f;
                x = x * (1.f - 0.45f * st.bodyMix) + bd * st.bodyMix;
            }
            (c ? r : l) = x * 2.3f;
        }
        break;
    }
    case kMallet: {
        float x = 0.f;
        if (st.strikePos < st.strikeLen) {
            x = st.strikeAmp * std::sin(kPi * (float(st.strikePos) + 0.5f) / float(st.strikeLen));
            ++st.strikePos;
        }
        for (int k = 0; k < st.modes; ++k) {
            const float nr = st.zr[k] * st.cr[k] - st.zi[k] * st.ci[k] + x;
            const float ni = st.zr[k] * st.ci[k] + st.zi[k] * st.cr[k];
            st.zr[k] = nr;
            st.zi[k] = ni;
            l += ni * st.mAmp[k] * st.mPanL[k];
            r += ni * st.mAmp[k] * st.mPanR[k];
        }
        if (st.noiseEnv > 1e-5f) {
            const float n = rng.bi(), hp = n - st.noiseHp;
            st.noiseHp = n;
            l += hp * st.noiseEnv;
            r += hp * st.noiseEnv;
            st.noiseEnv *= 0.9985f;
        }
        break;
    }
    case kFm: {
        const float un = 1.f / std::sqrt(float(uni));
        for (int u = 0; u < uni; ++u) {
            float out[2];
            for (int c = 0; c < 2; ++c) {
                float* ph = st.ph[u][c];
                float* fbp = st.fbPrev[u][c];
                const float fbv = st.fb * 0.5f * (fbp[0] + fbp[1]);
                float y = 0.f;
                switch (st.algo) {
                case 0: {   // B -> A -> C
                    const float b = fsin(ph[1] + fbv);
                    fbp[1] = fbp[0]; fbp[0] = b;
                    const float a = fsin(ph[0] + st.iB * b);
                    y = fsin(ph[2] + st.iA * a);
                    break;
                }
                case 1: {   // (A + B) -> C
                    const float b = fsin(ph[1] + fbv);
                    fbp[1] = fbp[0]; fbp[0] = b;
                    const float a = fsin(ph[0]);
                    y = fsin(ph[2] + st.iA * a + st.iB * b);
                    break;
                }
                case 2: {   // A -> C and A -> B, two carriers (tine + bell)
                    const float a = fsin(ph[0] + fbv);
                    fbp[1] = fbp[0]; fbp[0] = a;
                    y = fsin(ph[2] + st.iA * a) + st.lvlB * fsin(ph[1] + st.iA * a * 0.5f);
                    y *= 0.8f;
                    break;
                }
                case 3: {   // A -> C, B alone
                    const float a = fsin(ph[0] + fbv);
                    fbp[1] = fbp[0]; fbp[0] = a;
                    y = (fsin(ph[2] + st.iA * a) + st.lvlB * fsin(ph[1])) * 0.8f;
                    break;
                }
                case 4: {   // additive: C (with feedback), A and B as harmonics
                    const float cc = fsin(ph[2] + fbv);
                    fbp[1] = fbp[0]; fbp[0] = cc;
                    y = (cc + st.iA * kTwoPi / 12.f * fsin(ph[0]) + st.lvlB * fsin(ph[1])) * 0.6f;
                    break;
                }
                default: {   // B -> A -> C plus B -> C
                    const float b = fsin(ph[1] + fbv);
                    fbp[1] = fbp[0]; fbp[0] = b;
                    const float a = fsin(ph[0] + st.iB * b);
                    y = fsin(ph[2] + st.iA * a + st.iB * b * 0.5f);
                    break;
                }
                }
                for (int o = 0; o < 3; ++o) {
                    ph[o] += st.fmInc[u][c][o];
                    if (ph[o] >= 1.f) ph[o] -= 1.f;
                }
                out[c] = y;
            }
            const float pl = uni > 1 ? v.panL(u) * 1.414f : 1.f, pr = uni > 1 ? v.panR(u) * 1.414f : 1.f;
            l += out[0] * pl * un;
            r += out[1] * pr * un;
        }
        l *= 0.36f;
        r *= 0.36f;
        break;
    }
    case kOrgan: {
        const float un = 1.f / std::sqrt(float(uni));
        for (int u = 0; u < uni; ++u) {
            float y = 0.f;
            for (int k = 0; k < 8; ++k) {
                if (st.oamp[k] > 0.f) y += st.oamp[k] * fsin(st.oph[u][k]);
                st.oph[u][k] += st.oinc[u][k];
                if (st.oph[u][k] >= 1.f) st.oph[u][k] -= 1.f;
            }
            const float pl = uni > 1 ? v.panL(u) * 1.414f : 1.f, pr = uni > 1 ? v.panR(u) * 1.414f : 1.f;
            l += y * pl * un;
            r += y * pr * un;
        }
        if (st.clickLeft > 0) {   // key click: contact bounce
            --st.clickLeft;
            const float c = rng.bi() * 0.12f * float(st.clickLeft) / (0.003f * sr_);
            l += c;
            r += c;
        }
        l *= 0.26f;
        r *= 0.26f;
        break;
    }
    case kChoir: {
        float sl = 0.f, sr = 0.f;
        for (int k = 0; k < st.singers; ++k) {
            bool w;
            const float x = st.singer[k].process(dsp::Wave::Saw, st.sDt[k], 0.5f, w);
            sl += x * (1.f - st.sPan[k]) * 0.5f;
            sr += x * (1.f + st.sPan[k]) * 0.5f;
        }
        st.srcLpL += (sl - st.srcLpL) * st.srcCoef;
        st.srcLpR += (sr - st.srcLpR) * st.srcCoef;
        const float nb = st.breath * 0.6f;
        const float inL = st.srcLpL + rng.bi() * nb, inR = st.srcLpR + rng.bi() * nb;
        for (int f = 0; f < 5; ++f) {
            l += st.fL[f].process(inL) * st.fG[f];
            r += st.fR[f].process(inR) * st.fG[f];
        }
        l *= st.choirGain;
        r *= st.choirGain;
        break;
    }
    default:
        break;
    }
    outL += l;
    outR += r;
}

} // namespace blenda::engine

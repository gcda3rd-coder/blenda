// SPDX-License-Identifier: AGPL-3.0-or-later
// Blenda - Copyright (C) 2026 the Blenda authors (see AUTHORS).
// Free software under the GNU Affero General Public License v3 or later; see LICENSE.
//
// Offline renderer: plays a short phrase through Blenda and writes a 24-bit WAV.
//   blenda_render out.wav [param=value ...]
// Parameter ids are the stable ids, e.g. l1.f.cutoff=1200 l2.on=1 g.rev.level=-6
#include "blenda/engine/Preset.h"
#include "blenda/engine/Synth.h"

#include <cstdio>
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

using namespace blenda;

static void writeWav(const char* path, const std::vector<float>& L, const std::vector<float>& R, int sr) {
    FILE* f = std::fopen(path, "wb");
    if (!f) { std::perror(path); std::exit(1); }
    const uint32_t n = uint32_t(L.size()), data = n * 6;
    auto u32 = [&](uint32_t v) { std::fwrite(&v, 4, 1, f); };
    auto u16 = [&](uint16_t v) { std::fwrite(&v, 2, 1, f); };
    std::fwrite("RIFF", 1, 4, f); u32(36 + data); std::fwrite("WAVEfmt ", 1, 8, f);
    u32(16); u16(1); u16(2); u32(uint32_t(sr)); u32(uint32_t(sr) * 6); u16(6); u16(24);
    std::fwrite("data", 1, 4, f); u32(data);
    for (uint32_t i = 0; i < n; ++i)
        for (float x : { L[i], R[i] }) {
            const int32_t v = int32_t(std::lround(std::clamp(x, -1.f, 1.f) * 8388607.f));
            std::fwrite(&v, 3, 1, f);
        }
    std::fclose(f);
}

int main(int argc, char** argv) {
    if (argc < 2) {
        std::fprintf(stderr, "usage: %s out.wav|- [--preset file.json] [--library dir] [--phrase chords|pad|bass|lead|keys|drums]\n"
                             "          [--measure] [id=value ...]\n", argv[0]);
        return 2;
    }
    if (std::string(argv[1]) == "--dump-params") {   // parameter table as JSON, for tools
        std::printf("[\n");
        char id[64];
        for (int i = 0; i < params::kNumGlobalParams + params::kNumLayerParams; ++i) {
            const params::Def& d = params::defOf(i);
            params::fullId(i, id, sizeof id);
            std::printf("  {\"id\": \"%s\", \"name\": \"%s\", \"min\": %g, \"max\": %g, \"default\": %g, \"choices\": [", id, d.name,
                        double(d.minValue), double(d.maxValue), double(d.defaultValue));
            for (int c = 0; c < d.numChoices(); ++c) std::printf("%s\"%s\"", c ? ", " : "", d.choices[c]);
            std::printf("]}%s\n", i + 1 < params::kNumGlobalParams + params::kNumLayerParams ? "," : "");
        }
        std::printf("]\n");
        return 0;
    }
    const int sr = 48000;
    engine::Synth synth;
    engine::SampleBank bank;
    std::string phrase = "chords", presetPath, libraryDir;
    bool measure = false;
    for (int a = 2; a < argc; ++a) {
        const std::string arg = argv[a];
        if (arg == "--preset" && a + 1 < argc) presetPath = argv[a + 1];
        if (arg == "--library" && a + 1 < argc) libraryDir = argv[a + 1];
    }
    if (!libraryDir.empty()) bank.scanLibrary(libraryDir);
    synth.setSampleBank(&bank);
    if (!presetPath.empty()) {
        engine::Preset pr;
        std::string err;
        if (!pr.load(presetPath, &err)) { std::fprintf(stderr, "%s\n", err.c_str()); return 1; }
        std::vector<std::string> warn;
        pr.apply(synth, &bank, &warn);
        for (auto& w : warn) std::fprintf(stderr, "warning: %s\n", w.c_str());
    }
    for (int a = 2; a < argc; ++a) {
        std::string arg = argv[a];
        if ((arg == "--preset" || arg == "--library") && a + 1 < argc) { ++a; continue; }
        if (arg == "--measure") { measure = true; continue; }
        if (arg == "--phrase" && a + 1 < argc) { phrase = argv[++a]; continue; }
        const auto eq = arg.find('=');
        const int idx = eq == std::string::npos ? -1 : params::indexOfId(arg.substr(0, eq).c_str());
        if (idx < 0) { std::fprintf(stderr, "unknown parameter: %s\n", arg.c_str()); return 2; }
        float v = 0.f;
        if (!params::parse(params::defOf(idx), arg.substr(eq + 1).c_str(), v)) { std::fprintf(stderr, "bad value: %s\n", arg.c_str()); return 2; }
        synth.params().set(idx, v);
    }
    synth.prepare(sr, 256);
    struct N { double t, len; int note, vel; };
    std::vector<N> notes;
    if (phrase == "bass") {
        const int seq[] = { 36, 36, 48, 36, 39, 36, 43, 41 };
        for (int k = 0; k < 16; ++k) notes.push_back({ k * 0.25, 0.2, seq[k % 8], 90 + (k % 4 == 0) * 30 });
    } else if (phrase == "lead") {
        const int seq[] = { 72, 74, 75, 79, 77, 75, 74, 70 };
        for (int k = 0; k < 8; ++k) notes.push_back({ k * 0.5, 0.45, seq[k], 100 });
    } else if (phrase == "drums") {
        // two bars of a groove: kick, snare, hats, a crash, toms
        for (int k = 0; k < 16; ++k) {
            const double t0 = k * 0.125;
            notes.push_back({ t0, 0.1, 42, k % 2 ? 70 : 100 });
            if (k % 8 == 0 || k == 6) notes.push_back({ t0, 0.1, 36, 115 });
            if (k % 8 == 4) notes.push_back({ t0, 0.1, 38, 110 });
        }
        notes.push_back({ 2.0, 0.1, 49, 120 }); notes.push_back({ 2.0, 0.1, 36, 120 });
        for (int k = 0; k < 4; ++k) notes.push_back({ 2.5 + k * 0.125, 0.1, 47 - k * 2, 105 });
        for (int k = 0; k < 6; ++k) notes.push_back({ 3.0 + k * 0.2, 0.15, 60 + k * 3, 100 });
    } else if (phrase == "keys") {
        const int mel[] = { 60, 64, 67, 72, 71, 67, 64, 62, 60, 55, 59, 62, 67 };
        for (int k = 0; k < 13; ++k) notes.push_back({ k * 0.3, 0.28, mel[k], 70 + (k * 7) % 50 });
        for (int n : { 48, 55, 64, 67 }) notes.push_back({ 4.0, 1.8, n, 90 });
    } else {
        const int ch[4][4] = { { 48, 55, 60, 64 }, { 45, 52, 57, 60 }, { 41, 48, 53, 57 }, { 43, 50, 55, 59 } };
        const double len = phrase == "pad" ? 2.6 : 1.35, step = phrase == "pad" ? 2.8 : 1.5;
        for (int c = 0; c < 4; ++c) for (int k = 0; k < 4; ++k) notes.push_back({ c * step, len, ch[c][k], 96 });
    }
    double end = 0;
    for (auto& n : notes) end = std::max(end, n.t + n.len);
    const int total = int((end + 3.0) * sr);
    std::vector<float> L(static_cast<size_t>(total)), R(static_cast<size_t>(total));
    std::vector<engine::MidiEvent> ev;
    for (int pos = 0; pos < total; pos += 256) {
        const int m = std::min(256, total - pos);
        ev.clear();
        for (auto& n : notes) {
            const int on = int(n.t * sr), off = int((n.t + n.len) * sr);
            if (on >= pos && on < pos + m) ev.push_back({ on - pos, 0x90, uint8_t(n.note), uint8_t(n.vel) });
            if (off >= pos && off < pos + m) ev.push_back({ off - pos, 0x80, uint8_t(n.note), 0 });
        }
        std::sort(ev.begin(), ev.end(), [](auto& a, auto& b) { return a.offset < b.offset; });
        synth.process(L.data() + pos, R.data() + pos, m, ev.data(), int(ev.size()), 0.0);
    }
    float peak = 0.f;
    for (size_t i = 0; i < L.size(); ++i) peak = std::max(peak, std::max(std::fabs(L[i]), std::fabs(R[i])));
    if (measure) {
        // loudest 400 ms (momentary loudness, unweighted): what the ear compares when switching presets
        const size_t w = size_t(0.4 * sr), hop = size_t(0.1 * sr);
        double best = 0, sum = 0;
        for (size_t s = 0; s + w <= L.size(); s += hop) {
            double e = 0;
            for (size_t i = s; i < s + w; ++i) e += 0.5 * (double(L[i]) * double(L[i]) + double(R[i]) * double(R[i]));
            best = std::max(best, e / double(w));
            sum += e;
        }
        std::printf("loudness %.2f dB  peak %.2f dB\n", 10.0 * std::log10(best + 1e-12), 20.0 * std::log10(double(peak) + 1e-9));
        (void)sum;
    }
    if (std::string(argv[1]) == "-") return 0;
    writeWav(argv[1], L, R, sr);
    std::printf("wrote %s (%.1f s, peak %.1f dBFS)\n", argv[1], double(total) / sr, 20.0 * std::log10(double(peak) + 1e-9));
    return 0;
}

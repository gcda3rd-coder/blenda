// SPDX-License-Identifier: AGPL-3.0-or-later
// Blenda - Copyright (C) 2026 the Blenda authors (see AUTHORS).
// Free software under the GNU Affero General Public License v3 or later; see LICENSE.
//
// Offline renderer: plays a short phrase through Blenda and writes a 24-bit WAV.
//   blenda_render out.wav [param=value ...]
// Parameter ids are the stable ids, e.g. l1.f.cutoff=1200 l2.on=1 g.rev.level=-6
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
    if (argc < 2) { std::fprintf(stderr, "usage: %s out.wav [id=value ...] [--phrase chords|bass|lead]\n", argv[0]); return 2; }
    const int sr = 48000;
    engine::Synth synth;
    std::string phrase = "chords";
    for (int a = 2; a < argc; ++a) {
        std::string arg = argv[a];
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
    } else {
        const int ch[4][4] = { { 48, 55, 60, 64 }, { 45, 52, 57, 60 }, { 41, 48, 53, 57 }, { 43, 50, 55, 59 } };
        for (int c = 0; c < 4; ++c) for (int k = 0; k < 4; ++k) notes.push_back({ c * 1.5, 1.35, ch[c][k], 96 });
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
    writeWav(argv[1], L, R, sr);
    std::printf("wrote %s (%.1f s, peak %.1f dBFS)\n", argv[1], double(total) / sr, 20.0 * std::log10(double(peak) + 1e-9));
    return 0;
}

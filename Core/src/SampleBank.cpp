// SPDX-License-Identifier: AGPL-3.0-or-later
// Blenda - Copyright (C) 2026 the Blenda authors (see AUTHORS).
// Free software under the GNU Affero General Public License v3 or later; see LICENSE.
#include "blenda/engine/SampleBank.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace blenda::engine {

int SampleBank::addInstrument(const std::string& name, const std::string& category, const std::string& credit) {
    instruments_.push_back({ name, category, credit, {} });
    return int(instruments_.size()) - 1;
}

void SampleBank::addZone(int instrument, SampleZone z, const std::vector<float>& L, const std::vector<float>& R) {
    const std::vector<float>& r = R.empty() ? L : R;
    z.L.assign(L.size() + 4, 0.f);
    z.R.assign(L.size() + 4, 0.f);
    std::copy(L.begin(), L.end(), z.L.begin() + 1);
    std::copy(r.begin(), r.begin() + std::ptrdiff_t(std::min(r.size(), L.size())), z.R.begin() + 1);
    if (z.looped()) {   // wrap padding so interpolation across the loop point is seamless
        const int ls = z.loopStart, le = std::min(z.loopEnd, int(L.size()) - 1);
        z.loopEnd = le;
        for (int k = 1; k <= 3 && le + k < int(z.L.size()) - 1; ++k) {
            z.L[size_t(le + k + 1)] = z.L[size_t(ls + k)];
            z.R[size_t(le + k + 1)] = z.R[size_t(ls + k)];
        }
    }
    instruments_[size_t(instrument)].zones.push_back(std::move(z));
}

int SampleBank::find(const std::string& name) const noexcept {
    for (size_t i = 0; i < instruments_.size(); ++i)
        if (instruments_[i].name == name) return int(i);
    return -1;
}

const SampleZone* SampleBank::pick(int instrument, int note, int velocity, uint32_t rr) const noexcept {
    if (instrument < 0 || instrument >= int(instruments_.size())) return nullptr;
    const auto& zs = instruments_[size_t(instrument)].zones;
    if (zs.empty()) return nullptr;
    // matching zones (key and velocity); round-robin among them
    int count = 0;
    for (const auto& z : zs)
        if (note >= z.loKey && note <= z.hiKey && velocity >= z.loVel && velocity <= z.hiVel) ++count;
    if (count > 0) {
        int want = int(rr % uint32_t(count));
        for (const auto& z : zs)
            if (note >= z.loKey && note <= z.hiKey && velocity >= z.loVel && velocity <= z.hiVel && want-- == 0) return &z;
    }
    // nothing covers it: nearest key range, then nearest velocity
    const SampleZone* best = nullptr;
    int bestD = 1 << 30;
    for (const auto& z : zs) {
        const int dk = note < z.loKey ? z.loKey - note : note > z.hiKey ? note - z.hiKey : 0;
        const int dv = velocity < z.loVel ? z.loVel - velocity : velocity > z.hiVel ? velocity - z.hiVel : 0;
        const int d = dk * 256 + dv;
        if (d < bestD) { bestD = d; best = &z; }
    }
    return best;
}

namespace {
uint32_t rd32(const unsigned char* p) { return uint32_t(p[0]) | uint32_t(p[1]) << 8 | uint32_t(p[2]) << 16 | uint32_t(p[3]) << 24; }
uint16_t rd16(const unsigned char* p) { return uint16_t(p[0] | p[1] << 8); }
} // namespace

bool SampleBank::readWav(const std::string& path, std::vector<float>& L, std::vector<float>& R, float& sampleRate,
                         int& loopStart, int& loopEnd, std::string* error) {
    auto fail = [&](const char* m) { if (error) *error = path + ": " + m; return false; };
    FILE* f = std::fopen(path.c_str(), "rb");
    if (!f) return fail("cannot open");
    std::vector<unsigned char> d;
    unsigned char buf[65536];
    size_t got;
    while ((got = std::fread(buf, 1, sizeof buf, f)) > 0) d.insert(d.end(), buf, buf + got);
    std::fclose(f);
    if (d.size() < 12 || std::memcmp(d.data(), "RIFF", 4) || std::memcmp(d.data() + 8, "WAVE", 4)) return fail("not a WAV file");
    int fmt = 0, ch = 0, bits = 0;
    const unsigned char* data = nullptr;
    size_t dataLen = 0;
    loopStart = loopEnd = -1;
    for (size_t p = 12; p + 8 <= d.size();) {
        const uint32_t len = rd32(&d[p + 4]);
        const unsigned char* c = &d[p + 8];
        const size_t avail = std::min<size_t>(len, d.size() - p - 8);
        if (!std::memcmp(&d[p], "fmt ", 4) && avail >= 16) {
            fmt = rd16(c); ch = rd16(c + 2); sampleRate = float(rd32(c + 4)); bits = rd16(c + 14);
            if (fmt == 0xFFFE && avail >= 26) fmt = rd16(c + 24);   // WAVE_FORMAT_EXTENSIBLE sub-format
        } else if (!std::memcmp(&d[p], "data", 4)) {
            data = c; dataLen = avail;
        } else if (!std::memcmp(&d[p], "smpl", 4) && avail >= 36 + 24 && rd32(c + 28) > 0) {
            loopStart = int(rd32(c + 36 + 8));
            loopEnd = int(rd32(c + 36 + 12));
        }
        p += 8 + len + (len & 1);
    }
    if (!data || ch < 1 || ch > 2) return fail("unsupported layout");
    if (!((fmt == 1 && (bits == 16 || bits == 24 || bits == 32)) || (fmt == 3 && bits == 32))) return fail("unsupported sample format");
    const size_t bpf = size_t(bits / 8) * size_t(ch), n = dataLen / bpf;
    L.resize(n);
    R.clear();
    if (ch == 2) R.resize(n);
    for (size_t i = 0; i < n; ++i)
        for (int c = 0; c < ch; ++c) {
            const unsigned char* s = data + i * bpf + size_t(c) * size_t(bits / 8);
            float v;
            if (fmt == 3) { std::memcpy(&v, s, 4); }
            else if (bits == 16) v = float(int16_t(rd16(s))) / 32768.f;
            else if (bits == 24) v = float(int32_t(uint32_t(s[0]) << 8 | uint32_t(s[1]) << 16 | uint32_t(s[2]) << 24) >> 8) / 8388608.f;
            else v = float(int32_t(rd32(s))) / 2147483648.f;
            (c == 0 ? L : R)[i] = v;
        }
    return true;
}

} // namespace blenda::engine

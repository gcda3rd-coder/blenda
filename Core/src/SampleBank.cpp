// SPDX-License-Identifier: AGPL-3.0-or-later
// Blenda - Copyright (C) 2026 the Blenda authors (see AUTHORS).
// Free software under the GNU Affero General Public License v3 or later; see LICENSE.
#include "blenda/engine/SampleBank.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <map>
#include <sstream>

#define DR_FLAC_IMPLEMENTATION
#define DR_FLAC_NO_STDIO_WIDE
#if defined(__GNUC__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wconversion"
#pragma GCC diagnostic ignored "-Wsign-conversion"
#pragma GCC diagnostic ignored "-Wshadow"
#pragma GCC diagnostic ignored "-Wdouble-promotion"
#pragma GCC diagnostic ignored "-Wpedantic"
#pragma GCC diagnostic ignored "-Wunused-function"
#pragma GCC diagnostic ignored "-Wimplicit-fallthrough"
#endif
#include "../third_party/dr_flac.h"
#if defined(__GNUC__)
#pragma GCC diagnostic pop
#endif

namespace blenda::engine {

size_t SampleInstrument::bytes() const noexcept {
    size_t b = 0;
    for (const auto& z : zones) b += (z.L.size() + z.R.size()) * sizeof(int16_t);
    return b;
}

int SampleBank::addInstrument(const std::string& name, const std::string& category, const std::string& credit) {
    auto inst = std::make_unique<SampleInstrument>();
    inst->name = name;
    inst->category = category;
    inst->credit = credit;
    instruments_.push_back(std::move(inst));
    return int(instruments_.size()) - 1;
}

namespace {
inline int16_t toI16(float x) noexcept { return int16_t(std::lround(std::clamp(x, -1.f, 1.f) * 32767.f)); }

void fillZone(SampleZone& z, const std::vector<float>& L, const std::vector<float>& R) {
    const std::vector<float>& r = R.empty() ? L : R;
    z.L.assign(L.size() + 4, 0);
    z.R.assign(L.size() + 4, 0);
    for (size_t i = 0; i < L.size(); ++i) {
        z.L[i + 1] = toI16(L[i]);
        z.R[i + 1] = toI16(i < r.size() ? r[i] : 0.f);
    }
    if (z.looped()) {   // wrap padding so interpolation across the loop point is seamless
        const int le = std::min(z.loopEnd, int(L.size()) - 1);
        z.loopEnd = le;
        for (int k = 1; k <= 3 && le + k + 1 < int(z.L.size()); ++k) {
            z.L[size_t(le + k + 1)] = z.L[size_t(z.loopStart + k)];
            z.R[size_t(le + k + 1)] = z.R[size_t(z.loopStart + k)];
        }
    }
}
} // namespace

void SampleBank::addZone(int instrument, SampleZone z, const std::vector<float>& L, const std::vector<float>& R) {
    SampleInstrument& inst = *instruments_[size_t(instrument)];
    fillZone(z, L, R);
    inst.zones.push_back(std::move(z));
    inst.ready.store(true, std::memory_order_release);   // built in code: ready as zones are added (tests)
}

void SampleBank::markReady(int instrument) noexcept {
    instruments_[size_t(instrument)]->ready.store(true, std::memory_order_release);
}

// ---------------------------------------------------------------- SFZ
namespace {
int noteFromSfz(const std::string& v) {
    if (v.empty()) return -1;
    if (std::isdigit(static_cast<unsigned char>(v[0])) || v[0] == '-') return std::atoi(v.c_str());
    static const int names[7] = { 9, 11, 0, 2, 4, 5, 7 };   // a b c d e f g
    const char c = char(std::tolower(static_cast<unsigned char>(v[0])));
    if (c < 'a' || c > 'g') return -1;
    int n = names[c - 'a'];
    size_t i = 1;
    if (i < v.size() && v[i] == '#') { ++n; ++i; }
    else if (i < v.size() && v[i] == 'b') { --n; ++i; }
    return 12 * (std::atoi(v.c_str() + i) + 1) + n;   // SFZ: c4 = 60
}

struct Opcodes {
    std::map<std::string, std::string> kv;
    std::string get(const char* k, const std::string& d = {}) const { auto it = kv.find(k); return it == kv.end() ? d : it->second; }
    double num(const char* k, double d) const { auto it = kv.find(k); return it == kv.end() ? d : std::atof(it->second.c_str()); }
};
} // namespace

bool SampleBank::parseSfz(SampleInstrument& inst, std::string* error) {
    std::ifstream in(inst.path);
    if (!in) { if (error) *error = inst.path + ": cannot open"; return false; }
    std::stringstream ss;
    std::string line;
    while (std::getline(in, line)) {   // strip // comments
        const auto c = line.find("//");
        if (c != std::string::npos) line.resize(c);
        ss << line << '\n';
    }
    const std::string text = ss.str();
    const std::filesystem::path base = std::filesystem::path(inst.path).parent_path();
    std::string defaultPath;
    Opcodes global, group, region;
    enum { None, Control, Global, Group, Region } scope = None;
    std::vector<SampleZone> zones;
    auto flushRegion = [&]() -> bool {
        if (scope != Region) return true;
        Opcodes all = global;
        for (auto& kv : group.kv) all.kv[kv.first] = kv.second;
        for (auto& kv : region.kv) all.kv[kv.first] = kv.second;
        region.kv.clear();
        const std::string sample = all.get("sample");
        if (sample.empty() || all.get("trigger", "attack") != "attack") return true;   // release samples: not yet
        std::string rel = defaultPath + sample;
        std::replace(rel.begin(), rel.end(), '\\', '/');
        SampleZone z;
        const int key = noteFromSfz(all.get("key"));
        z.root = noteFromSfz(all.get("pitch_keycenter", key >= 0 ? std::to_string(key) : "60"));
        z.loKey = key >= 0 ? key : noteFromSfz(all.get("lokey", "0"));
        z.hiKey = key >= 0 ? key : noteFromSfz(all.get("hikey", "127"));
        z.loVel = int(all.num("lovel", 1));
        z.hiVel = int(all.num("hivel", 127));
        z.tuneCents = float(all.num("tune", 0) + all.num("transpose", 0) * 100.0);
        z.gainDb = float(all.num("volume", 0));
        std::vector<float> L, R;
        int ls = -1, le = -1;
        float sr = 48000.f;
        if (!readAudio((base / rel).string(), L, R, sr, ls, le, error)) return false;
        z.sampleRate = sr;
        const std::string mode = all.get("loop_mode", ls >= 0 ? "loop_continuous" : "no_loop");
        if (mode == "loop_continuous" || mode == "loop_sustain") {
            z.loopStart = int(all.num("loop_start", ls));
            z.loopEnd = int(all.num("loop_end", le));
        }
        fillZone(z, L, R);
        zones.push_back(std::move(z));
        return true;
    };
    size_t i = 0;
    const size_t n = text.size();
    while (i < n) {
        if (std::isspace(static_cast<unsigned char>(text[i]))) { ++i; continue; }
        if (text[i] == '<') {
            const size_t e = text.find('>', i);
            if (e == std::string::npos) break;
            const std::string h = text.substr(i + 1, e - i - 1);
            if (!flushRegion()) return false;
            if (h == "control") scope = Control;
            else if (h == "global" || h == "master") { scope = Global; group.kv.clear(); }
            else if (h == "group") { scope = Group; group.kv.clear(); }
            else if (h == "region") { scope = Region; region.kv.clear(); }
            else scope = None;
            i = e + 1;
            continue;
        }
        // opcode=value; the value runs to the next opcode, header or line end (sample names may have spaces)
        const size_t eq = text.find('=', i);
        if (eq == std::string::npos) break;
        const std::string key = text.substr(i, eq - i);
        size_t v = eq + 1, end = v;
        while (end < n && text[end] != '\n' && text[end] != '<') {
            if (std::isspace(static_cast<unsigned char>(text[end]))) {   // next "word=" starts a new opcode
                size_t k = end;
                while (k < n && (text[k] == ' ' || text[k] == '\t')) ++k;
                size_t w = k;
                while (w < n && (std::isalnum(static_cast<unsigned char>(text[w])) || text[w] == '_')) ++w;
                if (w > k && w < n && text[w] == '=') break;
            }
            ++end;
        }
        std::string val = text.substr(v, end - v);
        while (!val.empty() && std::isspace(static_cast<unsigned char>(val.back()))) val.pop_back();
        if (scope == Control && key == "default_path") defaultPath = val;
        else if (scope == Global) global.kv[key] = val;
        else if (scope == Group) group.kv[key] = val;
        else if (scope == Region) region.kv[key] = val;
        i = end;
    }
    if (!flushRegion()) return false;
    if (zones.empty()) { if (error) *error = inst.path + ": no regions"; return false; }
    inst.zones = std::move(zones);
    return true;
}

int SampleBank::scanLibrary(const std::string& dir) {
    namespace fs = std::filesystem;
    std::vector<std::unique_ptr<SampleInstrument>> found;
    std::error_code ec;
    for (const auto& cat : fs::directory_iterator(dir, ec)) {
        if (!cat.is_directory()) continue;
        for (const auto& f : fs::directory_iterator(cat.path(), ec)) {
            if (f.path().extension() != ".sfz") continue;
            auto inst = std::make_unique<SampleInstrument>();
            inst->name = f.path().stem().string();
            inst->category = cat.path().filename().string();
            inst->path = f.path().string();
            std::ifstream in(inst->path);
            std::string line;
            for (int k = 0; k < 4 && std::getline(in, line); ++k)
                if (line.rfind("// Source: ", 0) == 0) inst->credit = line.substr(11);
            found.push_back(std::move(inst));
        }
    }
    std::sort(found.begin(), found.end(), [](const auto& a, const auto& b) {
        return a->category != b->category ? a->category < b->category : a->name < b->name;
    });
    for (auto& f : found) instruments_.push_back(std::move(f));
    return int(found.size());
}

bool SampleBank::load(int instrument, std::string* error) {
    if (instrument < 0 || instrument >= numInstruments()) return false;
    SampleInstrument& inst = *instruments_[size_t(instrument)];
    std::lock_guard<std::mutex> lock(loadMutex_);
    if (inst.ready.load(std::memory_order_acquire)) return true;
    if (inst.path.empty() || !parseSfz(inst, error)) return false;
    inst.ready.store(true, std::memory_order_release);
    return true;
}

bool SampleBank::beginUnload(int instrument) noexcept {
    if (!ready(instrument) || instruments_[size_t(instrument)]->path.empty()) return false;   // built in code: keep
    instruments_[size_t(instrument)]->ready.store(false, std::memory_order_release);
    return true;
}

void SampleBank::finishUnload(int instrument) {
    std::lock_guard<std::mutex> lock(loadMutex_);
    SampleInstrument& inst = *instruments_[size_t(instrument)];
    if (inst.ready.load(std::memory_order_acquire)) return;   // reloaded meanwhile
    std::vector<SampleZone>().swap(inst.zones);
}

int SampleBank::loadSfz(const std::string& path, const std::string& name, const std::string& category, std::string* error) {
    const int i = addInstrument(name, category);
    instruments_[size_t(i)]->path = path;
    return load(i, error) ? i : -1;
}

bool SampleBank::readAudio(const std::string& path, std::vector<float>& L, std::vector<float>& R, float& sampleRate,
                           int& loopStart, int& loopEnd, std::string* error) {
    std::string ext = std::filesystem::path(path).extension().string();
    for (auto& c : ext) c = char(std::tolower(static_cast<unsigned char>(c)));
    if (ext != ".flac") return readWav(path, L, R, sampleRate, loopStart, loopEnd, error);
    unsigned int ch = 0, sr = 0;
    drflac_uint64 frames = 0;
    float* data = drflac_open_file_and_read_pcm_frames_f32(path.c_str(), &ch, &sr, &frames, nullptr);
    if (!data || ch < 1) { if (error) *error = path + ": cannot decode FLAC"; return false; }
    L.resize(size_t(frames));
    R.clear();
    if (ch >= 2) R.resize(size_t(frames));
    for (size_t f = 0; f < size_t(frames); ++f) {
        L[f] = data[f * ch];
        if (ch >= 2) R[f] = data[f * ch + 1];
    }
    drflac_free(data, nullptr);
    sampleRate = float(sr);
    loopStart = loopEnd = -1;
    return true;
}

int SampleBank::find(const std::string& name) const noexcept {
    for (size_t i = 0; i < instruments_.size(); ++i)
        if (instruments_[i]->name == name) return int(i);
    return -1;
}

const SampleZone* SampleBank::pick(int instrument, int note, int velocity, uint32_t rr) const noexcept {
    if (!ready(instrument)) return nullptr;
    const auto& zs = instruments_[size_t(instrument)]->zones;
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

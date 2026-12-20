// SPDX-License-Identifier: AGPL-3.0-or-later
// Blenda - Copyright (C) 2026 the Blenda authors (see AUTHORS).
// Free software under the GNU Affero General Public License v3 or later; see LICENSE.
#include "TestUtil.h"
#include "blenda/engine/Preset.h"

#include <cstdlib>
#include <filesystem>
#include <fstream>

using namespace blenda;
using namespace blenda::params;
using namespace blenda::engine;
using namespace bt;
namespace fs = std::filesystem;

namespace {
void writeWav16(const fs::path& p, double hz, double amp, int frames, int sr = 44100) {
    std::ofstream f(p, std::ios::binary);
    auto u32 = [&](uint32_t v) { f.write(reinterpret_cast<const char*>(&v), 4); };
    auto u16 = [&](uint16_t v) { f.write(reinterpret_cast<const char*>(&v), 2); };
    f.write("RIFF", 4); u32(36 + uint32_t(frames) * 2); f.write("WAVEfmt ", 8);
    u32(16); u16(1); u16(1); u32(uint32_t(sr)); u32(uint32_t(sr) * 2); u16(2); u16(16);
    f.write("data", 4); u32(uint32_t(frames) * 2);
    for (int i = 0; i < frames; ++i) u16(uint16_t(int16_t(std::lround(amp * 32767 * std::sin(2 * PI * hz * i / sr)))));
}
} // namespace

TEST(sfz_reader_handles_groups_names_loops_and_round_robins) {
    const fs::path dir = fs::temp_directory_path() / "blenda_sfz_test";
    fs::remove_all(dir);
    fs::create_directories(dir / "Keys" / "My Inst" / "sub dir");
    writeWav16(dir / "Keys" / "My Inst" / "sub dir" / "c4 soft.wav", 261.63, 0.2, 44100);
    writeWav16(dir / "Keys" / "My Inst" / "sub dir" / "c4 hard.wav", 261.63, 0.6, 44100);
    writeWav16(dir / "Keys" / "My Inst" / "sub dir" / "a4 take1.wav", 440.0, 0.3, 4410);
    writeWav16(dir / "Keys" / "My Inst" / "sub dir" / "a4 take2.wav", 440.0, 0.5, 4410);
    {
        std::ofstream s(dir / "Keys" / "My Inst.sfz");
        s << "// Source: unit test, CC0\n<control> default_path=My Inst/sub dir/\n"
             "<global> volume=-6 // a comment\n"
             "<group> lokey=c3 hikey=f4 pitch_keycenter=c4\n"
             "<region> sample=c4 soft.wav hivel=64\n"
             "<region> sample=c4 hard.wav lovel=65 volume=0\n"
             "<group> lokey=f#4 hikey=127 pitch_keycenter=a4 loop_mode=loop_continuous loop_start=0 loop_end=4409\n"
             "<region> sample=a4 take1.wav seq_length=2 seq_position=1\n"
             "<region> sample=a4 take2.wav seq_length=2 seq_position=2\n"
             "<region> sample=c4 soft.wav trigger=release\n";
    }
    SampleBank bank;
    CHECK(bank.scanLibrary(dir.string()) == 1);
    const int i = bank.find("My Inst");
    CHECK(i == 0 && !bank.ready(i));
    CHECK(bank.instrument(i).category == "Keys" && bank.instrument(i).credit == "unit test, CC0");
    std::string err;
    CHECK_MSG(bank.load(i, &err), err);
    const auto& zs = bank.instrument(i).zones;
    CHECK(zs.size() == 4);   // the release region is skipped
    const SampleZone* soft = bank.pick(i, 60, 30, 0);
    const SampleZone* hard = bank.pick(i, 60, 100, 0);
    CHECK(soft && hard && soft != hard);
    CHECK(soft->loKey == 48 && soft->hiKey == 65 && soft->root == 60 && soft->hiVel == 64);
    CHECK(std::fabs(soft->gainDb + 6.f) < 1e-3f && std::fabs(hard->gainDb) < 1e-3f);   // global volume, region override
    CHECK(std::fabs(soft->sampleRate - 44100.f) < 1.f && soft->frames() == 44100);
    const SampleZone* t1 = bank.pick(i, 69, 100, 0);
    const SampleZone* t2 = bank.pick(i, 69, 100, 1);
    CHECK(t1 && t2 && t1 != t2 && t1->looped() && t1->loopEnd == 4409 && t1->root == 69);

    // play it through the synth: the a4 zone loops, plays in tune from a 44.1 kHz file at 48 kHz
    auto s = bench();
    auto& p = s->params();
    p.setLayer(0, params::Engine, 1.f);
    float d[8];
    engineDefaults(kSample, d);
    for (int k = 0; k < 8; ++k) p.setLayer(0, LayerParam(E1 + k), d[k]);
    p.setLayer(0, FiltType, 0.f);
    p.setLayer(0, Source, float(i));
    s->setSampleBank(&bank);
    std::vector<float> L, R;
    play(*s, Script().on(0.0, 71, 100), 1.0, L, R);   // B4 from the A4 zone
    const double got = strongestHz(L, size_t(0.3 * SR), 32768, 480, 510, 0.05);
    std::printf("    SFZ zone (A4, 44.1 kHz, looped 0.1 s) played as B4: %.2f Hz (want 493.88), still sounding: %s\n", got,
                rms(L, size_t(0.8 * SR), size_t(1.0 * SR)) > 0.05 ? "yes" : "no");
    CHECK(std::fabs(cents(got, 493.88)) < 3.0);
    CHECK(rms(L, size_t(0.8 * SR), size_t(1.0 * SR)) > 0.05);
    fs::remove_all(dir);
}

TEST(built_library_loads_and_plays) {
    const char* dir = std::getenv("BLENDA_LIBRARY");
    if (!dir) { std::printf("    (set BLENDA_LIBRARY to check a built library)\n"); return; }
    SampleBank bank;
    const int n = bank.scanLibrary(dir);
    std::printf("    library: %d instruments\n", n);
    CHECK(n > 0);
    size_t total = 0;
    int failed = 0;
    for (int i = 0; i < n; ++i) {
        std::string err;
        if (!bank.load(i, &err)) { std::printf("    FAILED %s: %s\n", bank.instrument(i).name.c_str(), err.c_str()); ++failed; continue; }
        total += bank.instrument(i).bytes();
    }
    std::printf("    all loaded: %.0f MB in memory (16-bit)\n", double(total) / 1e6);
    CHECK(failed == 0);
}

TEST(preset_round_trip_and_apply) {
    Synth a;
    a.prepare(SR, 256);
    auto& p = a.params();
    p.setLayer(0, params::Engine, float(kGranular));
    p.setLayer(0, Source, 2.f);   // "Bowed" table
    p.setLayer(1, On, 1.f);
    p.setLayer(1, Cutoff, 1234.5f);
    p.setLayer(3, Fx2Type, 5.f);
    p.setGlobal(RevSize, 77.f);
    a.setMacroTarget(2, 0, { layerIndex(1, Cutoff), -0.25f });
    Preset pr = Preset::capture(a, nullptr);
    pr.name = "Test \"quoted\" name";
    pr.category = "Pads Warm";
    pr.tags = { "warm", "slow" };
    pr.macroNames[2] = "Darkness";
    const std::string js = pr.toJson();
    Preset back;
    std::string err;
    CHECK_MSG(back.parse(js, &err), err);
    CHECK(back.name == pr.name && back.category == "Pads Warm" && back.tags.size() == 2 && back.macroNames[2] == "Darkness");
    CHECK(back.sources[0] == "table:Bowed");
    Synth b;
    b.prepare(SR, 256);
    b.params().setLayer(2, Volume, -20.f);   // must be reset by apply
    std::vector<std::string> warn;
    back.apply(b, nullptr, &warn);
    CHECK(warn.empty());
    int differ = 0;
    for (int i = 0; i < kNumParams; ++i) differ += std::fabs(a.params().get(i) - b.params().get(i)) > 1e-3f;
    CHECK(differ == 0);
    CHECK(b.macroTarget(2, 0).param == layerIndex(1, Cutoff) && std::fabs(b.macroTarget(2, 0).depth + 0.25f) < 1e-6f);
    // malformed and unknown content is reported, not crashed on
    CHECK(!back.parse("{ \"name\": ", &err));
    Preset odd;
    CHECK(odd.parse("{\"params\": {\"l9.nope\": 1, \"l1.volume\": -3}, \"sources\": {\"l1\": \"No Such\"}, \"macros\": [{\"macro\": 1, \"param\": \"master.volume\", \"depth\": 1}]}", &err));
    warn.clear();
    odd.apply(b, nullptr, &warn);
    std::printf("    odd preset warnings: %zu (unknown id, missing instrument, global macro target)\n", warn.size());
    CHECK(warn.size() == 3 && std::fabs(b.params().layer(0, Volume) + 3.f) < 1e-6f);
}

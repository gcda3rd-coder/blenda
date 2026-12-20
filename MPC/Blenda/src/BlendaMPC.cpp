// Blenda for MPC - the Blenda 4-layer workstation as an MPC instrument plugin.
// SPDX-License-Identifier: AGPL-3.0-or-later. Copyright (C) 2026 the Blenda authors.
//
// Signal flow: MIDI -> Blenda engine (4 layers: sample / granular / modelled / analog sources, filter,
// envelopes, LFOs, arpeggiator, per-layer EQ and 3 effects) -> shared reverb and delay -> limiter -> out.
// This is the same engine as the desktop plugin (the core sources are copied in by MPC/sync_core.py).
//
// The MPC sees 71 parameters:
//   Volume      output trim on top of each sound's own level (parameter 0: the MPC nudges it; harmless)
//   Sound       which of Blenda's 500 sounds is loaded (the full sound, all layers, from Content/Sounds)
//   Macro 1-8   the sound's eight macro controls (Tone, Attack, Release, Space, Blend, Motion, Character, Width)
//   per layer   On, Volume, Pan, Transpose, Cutoff, Resonance, Attack, Release, Reverb send, Delay send,
//               Arp on, Arp mode, Arp rate, Arp octaves
//   shared FX   Reverb size and level, Delay time, feedback and level
// Everything else about a sound (engines, oscillators, modulation, effects) comes with the Sound.
// Projects and MPC presets save the 71 values; Sound comes before the others, so on load the sound is
// rebuilt first and the saved tweaks are applied on top.
//
// Threads: process() only renders. Choosing a Sound sets the engine's values at once (no allocation) and
// wakes a loader thread, which loads the sample instruments the sound needs from Content/Library and
// releases the ones no longer used (after the audio thread has stopped every voice that could read them).
// A layer whose instrument is still loading is silent until it is ready.
//
// CPU (the 32-bit MPCs are slow): each layer is limited to 10 voices and 3 unison voices.

#include "mpc_plugin.h"
#include "mpc_resources.h"

#include "blenda/engine/Engines.h"
#include "blenda/engine/Preset.h"
#include "blenda/engine/SampleBank.h"
#include "blenda/engine/Synth.h"

#include <atomic>
#include <cstdlib>
#include <chrono>
#include <cmath>
#include <thread>
#include <vector>

namespace bp = blenda::params;
namespace be = blenda::engine;

namespace {

struct SoundInfo { const char* category; const char* name; const char* label; };
const SoundInfo kSounds[] = {
#include "sound_list.inc"
};
constexpr int kNumSounds = int(sizeof(kSounds) / sizeof(kSounds[0]));

constexpr int kMaxVoicesMpc = 10, kMaxUnisonMpc = 3;

// One exposed parameter: the MPC id/name, and the Blenda parameter it mirrors (-1: special).
struct Exposed { std::string id, name; int flat; };

// A sound compiled for real-time use: plain (parameter index, value) pairs and resolved sources.
struct CompiledSound {
    std::vector<std::pair<int, float>> values;
    float sources[bp::kNumLayers] = { -1, -1, -1, -1 };
    be::MacroTarget macros[be::Synth::kMacros][be::Synth::kTargetsPerMacro];
    bool ok = false;
};

mpc::Param fromDef(const std::string& id, const std::string& name, const bp::Def& d) {
    using bp::Scale;
    if (d.scale == Scale::Bool) return mpc::boolParam(id.c_str(), name.c_str(), d.defaultValue > 0.5f);
    if (d.scale == Scale::Choice) {
        std::vector<std::string> c;
        for (int k = 0; k < d.numChoices(); ++k) c.push_back(d.choices[k]);
        return mpc::choiceParam(id.c_str(), name.c_str(), c, int(d.defaultValue));
    }
    const char* unit = d.unit == bp::Unit::Db ? "dB" : d.unit == bp::Unit::Hz ? "Hz" : d.unit == bp::Unit::Sec ? "s"
                     : d.unit == bp::Unit::Pct ? "%" : d.unit == bp::Unit::St ? "st" : d.unit == bp::Unit::Ms ? "ms" : "";
    if (d.scale == Scale::Int) return mpc::intParam(id.c_str(), name.c_str(), int(d.minValue), int(d.maxValue), int(d.defaultValue), unit);
    if (d.scale == Scale::Log) return mpc::logParam(id.c_str(), name.c_str(), d.minValue, d.maxValue, d.defaultValue, unit,
                                                    d.unit == bp::Unit::Sec ? 3 : 0);
    return mpc::floatParam(id.c_str(), name.c_str(), d.minValue, d.maxValue, d.defaultValue, unit, d.unit == bp::Unit::Db ? 1 : 0);
}

} // namespace

class BlendaMPC : public mpc::Plugin {
public:
    enum { kVolume = 0, kSound = 1, kFirstMirrored = 2 };

    BlendaMPC() : mpc::Plugin(makeInfo()) {
        // ---- parameters (ids and order are permanent)
        addParam(mpc::floatParam("volume", "Volume", -24.f, 6.f, -3.f, "dB", 1));   // -3 dB: headroom for chords
        std::vector<std::string> labels;
        for (const auto& s : kSounds) labels.push_back(s.label);
        addParam(mpc::choiceParam("sound", "Sound", labels, 0));
        exposed_.push_back({ "volume", "Volume", -1 });
        exposed_.push_back({ "sound", "Sound", -1 });
        static const char* const macroNames[8] = { "Tone", "Attack", "Release", "Space", "Blend", "Motion", "Character", "Width" };
        for (int m = 0; m < 8; ++m)
            expose("macro" + std::to_string(m + 1), macroNames[m], bp::globalIndex(bp::GlobalParam(bp::Macro1 + m)));
        struct L { bp::LayerParam p; const char* id; const char* name; };
        static const L perLayer[] = {
            { bp::On, "on", "On" }, { bp::Volume, "vol", "Volume" }, { bp::Pan, "pan", "Pan" }, { bp::Transpose, "tr", "Transpose" },
            { bp::Cutoff, "cut", "Cutoff" }, { bp::Reso, "res", "Resonance" }, { bp::AAttack, "att", "Attack" }, { bp::ARelease, "rel", "Release" },
            { bp::Send1, "rev", "Reverb" }, { bp::Send2, "dly", "Delay" }, { bp::ArpOn, "arp", "Arp" }, { bp::ArpMode, "arpmode", "Arp Mode" },
            { bp::ArpRate, "arprate", "Arp Rate" }, { bp::ArpOct, "arpoct", "Arp Oct" },
        };
        for (int l = 0; l < bp::kNumLayers; ++l)
            for (const auto& e : perLayer)
                expose("l" + std::to_string(l + 1) + e.id, "L" + std::to_string(l + 1) + " " + e.name, bp::layerIndex(l, e.p));
        expose("revsize", "Rev Size", bp::globalIndex(bp::RevSize));
        expose("revlevel", "Rev Level", bp::globalIndex(bp::RevLevel));
        expose("dlytime", "Dly Time", bp::globalIndex(bp::DlyDiv));
        expose("dlyfb", "Dly Feedback", bp::globalIndex(bp::DlyFeedback));
        expose("dlylevel", "Dly Level", bp::globalIndex(bp::DlyLevel));

        // ---- sample library and sounds (Content/), compiled for real-time use
        synth_.setSampleBank(&bank_);
        bank_.scanLibrary(mpc::contentPath("Library"));
        compiled_.resize(size_t(kNumSounds));
        for (int i = 0; i < kNumSounds; ++i) compile(i);
        applySound(0, false);
        loadInUse();   // the default sound is ready to play straight away
    }

    ~BlendaMPC() override {
        quit_.store(true);
        if (worker_.joinable()) worker_.join();
    }

    void prepare(double sampleRate, int maxBlockSize) override {
        synth_.prepare(sampleRate, std::max(32, maxBlockSize));
        events_.reserve(1024);
        if (!worker_.joinable()) worker_ = std::thread([this] { workerLoop(); });
    }

    void reset() override { killPending_.store(true, std::memory_order_release); }

    void parameterChanged(int index, float plain) override {
        if (applying_) return;   // our own updates of the exposed values
        if (index == kVolume) { updateMaster(); return; }
        if (index == kSound) { applySound(int(std::lround(plain)), true); return; }
        const int flat = exposed_[size_t(index)].flat;
        if (flat >= 0) synth_.params().set(flat, plain);
    }

    void process(mpc::ProcessContext& ctx) override {
        inProcess_.store(true, std::memory_order_release);
        if (killPending_.exchange(false, std::memory_order_acq_rel)) synth_.stopAllVoices();   // before any voice renders
        events_.clear();
        for (int i = 0; i < ctx.numMidiEvents && events_.size() < events_.capacity(); ++i) {
            const auto& e = ctx.midi[i];
            if ((e.data[0] & 0xF0) == 0xF0) continue;
            events_.push_back({ e.sampleOffset, e.data[0], e.data[1], e.data[2] });
        }
        float* L = ctx.outputs[0];
        float* R = ctx.numOutputs > 1 ? ctx.outputs[1] : nullptr;
        const auto& tr = ctx.transport;
        const double tempo = tr.tempoValid ? tr.bpm : 0.0;
        if (R) {
            synth_.process(L, R, ctx.numFrames, events_.data(), int(events_.size()), tempo, tr.ppqValid ? tr.ppqPos : 0.0, tr.playing);
        }
        epoch_.fetch_add(1, std::memory_order_acq_rel);
        inProcess_.store(false, std::memory_order_release);
    }

    bool formatValue(int index, float plain, std::string& out) override {
        if (index < kFirstMirrored) return false;
        const int flat = exposed_[size_t(index)].flat;
        if (flat < 0) return false;
        char buf[48];
        bp::format(bp::defOf(flat), plain, buf, sizeof buf);
        out = buf;
        return true;
    }

private:
    static mpc::PluginInfo makeInfo() {
        mpc::PluginInfo i;
        i.name = "Blenda";
        i.vendor = "Blenda";
        i.uniqueId = MPC_FOURCC('B', 'F', '6', 'n');
        i.version = 1000;
        i.isInstrument = true;
        i.numInputs = 0;
        i.numOutputs = 2;
        return i;
    }

    void expose(const std::string& id, const std::string& name, int flat) {
        addParam(fromDef(id, name, bp::defOf(flat)));
        exposed_.push_back({ id, name, flat });
    }

    void compile(int i) {
        be::Preset p;
        const std::string path = mpc::contentPath(std::string("Sounds/") + kSounds[i].category + "/" + sanitize(kSounds[i].name) + ".json");
        if (!p.load(path)) return;
        CompiledSound& c = compiled_[size_t(i)];
        for (const auto& kv : p.params) {
            const int idx = bp::indexOfId(kv.first.c_str());
            if (idx >= 0) c.values.emplace_back(idx, kv.second);
        }
        // sources: resolved once, through a scratch synth (Preset::apply knows tables and instruments)
        scratch_.params().resetToDefaults();
        p.apply(scratch_, &bank_, nullptr, false);
        for (int l = 0; l < bp::kNumLayers; ++l)
            if (!p.sources[l].empty()) c.sources[l] = scratch_.params().layer(l, bp::Source);
        for (int m = 0; m < be::Synth::kMacros; ++m)
            for (int k = 0; k < be::Synth::kTargetsPerMacro; ++k) c.macros[m][k] = scratch_.macroTarget(m, k);
        c.ok = true;
    }

    static std::string sanitize(const std::string& n) {   // the preset generator's file naming
        std::string o;
        for (char ch : n) if (std::isalnum(static_cast<unsigned char>(ch)) || ch == ' ' || ch == '.' || ch == '_' || ch == '-') o += ch;
        return o;
    }

    // Sets the engine to sound i and the exposed values to match. Real-time safe (no allocation).
    void applySound(int i, bool fromHost) {
        i = std::clamp(i, 0, kNumSounds - 1);
        const CompiledSound& c = compiled_[size_t(i)];
        if (!c.ok) return;
        auto& st = synth_.params();
        st.resetToDefaults();
        for (const auto& kv : c.values) st.set(kv.first, kv.second);
        for (int l = 0; l < bp::kNumLayers; ++l) {
            if (c.sources[l] >= 0.f) st.setLayer(l, bp::Source, c.sources[l]);
            st.setLayer(l, bp::Voices, std::min(st.layer(l, bp::Voices), float(kMaxVoicesMpc)));
            st.setLayer(l, bp::Unison, std::min(st.layer(l, bp::Unison), float(kMaxUnisonMpc)));
        }
        for (int m = 0; m < be::Synth::kMacros; ++m)
            for (int k = 0; k < be::Synth::kTargetsPerMacro; ++k) synth_.setMacroTarget(m, k, c.macros[m][k]);
        soundMaster_ = st.global(bp::MasterVol);
        updateMaster();
        // the MPC's view of the exposed values follows the new sound
        applying_ = true;
        for (int p = kFirstMirrored; p < numParams(); ++p) set(p, st.get(exposed_[size_t(p)].flat));
        applying_ = false;
        killPending_.store(true, std::memory_order_release);   // notes of the old sound stop (their samples may go)
        if (fromHost) {
            notifyPending_.store(true);
            // Testing only: the SDK's simulator renders far faster than real time, so a background load can
            // never finish inside a render. BLENDA_MPC_SYNC_LOAD=1 loads here instead (never set on an MPC).
            if (syncLoadForTests_) loadInUse();
            else loadPending_.store(true, std::memory_order_release);
        }
    }

    void updateMaster() { synth_.params().setGlobal(bp::MasterVol, std::clamp(soundMaster_ + get(kVolume), -60.f, 6.f)); }

    // Loads what the layers use; releases instruments nobody uses (loader thread or constructor).
    void loadInUse() {
        bool used[1024] = {};
        for (int l = 0; l < bp::kNumLayers; ++l) {
            if (synth_.params().layer(l, bp::On) < 0.5f) continue;
            const int eng = int(synth_.params().layer(l, bp::Engine) + 0.5f), src = int(synth_.params().layer(l, bp::Source) + 0.5f);
            int inst = eng == be::kSample ? src : eng == be::kGranular && src >= be::numGrainTables() ? src - be::numGrainTables() : -1;
            if (inst >= 0 && inst < bank_.numInstruments() && inst < 1024) used[inst] = true;
        }
        be::loadInstrumentsInUse(synth_, bank_);
        std::vector<int> unloading;
        for (int i = 0; i < bank_.numInstruments() && i < 1024; ++i)
            if (!used[i] && bank_.beginUnload(i)) unloading.push_back(i);
        if (unloading.empty()) return;
        killPending_.store(true, std::memory_order_release);
        waitForAudioToPass();
        for (int i : unloading) bank_.finishUnload(i);
    }

    // Returns once a full process() call has run after this point, or the audio has been idle for 200 ms.
    void waitForAudioToPass() {
        const uint64_t e0 = epoch_.load(std::memory_order_acquire);
        for (int t = 0; t < 400; ++t) {
            if (epoch_.load(std::memory_order_acquire) >= e0 + 2 && !inProcess_.load(std::memory_order_acquire)) return;
            if (t >= 200 && epoch_.load() == e0 && !inProcess_.load(std::memory_order_acquire)) return;   // idle: the next block kills first
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
    }

    void workerLoop() {
        while (!quit_.load()) {
            if (loadPending_.exchange(false, std::memory_order_acq_rel)) loadInUse();
            if (notifyPending_.exchange(false)) {
                for (int p = kFirstMirrored; p < numParams(); ++p) notifyHostParameterChanged(p);
                requestDisplayUpdate();
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(15));
        }
    }

    be::Synth synth_, scratch_;
    be::SampleBank bank_;
    std::vector<Exposed> exposed_;
    std::vector<CompiledSound> compiled_;
    std::vector<be::MidiEvent> events_;
    std::thread worker_;
    std::atomic<bool> quit_ { false }, loadPending_ { false }, notifyPending_ { false }, killPending_ { false }, inProcess_ { false };
    std::atomic<uint64_t> epoch_ { 0 };
    bool applying_ = false;
    const bool syncLoadForTests_ = std::getenv("BLENDA_MPC_SYNC_LOAD") != nullptr;
    float soundMaster_ = 0.f;
};

MPC_PLUGIN_ENTRY(BlendaMPC)

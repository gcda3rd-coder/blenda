// SPDX-License-Identifier: AGPL-3.0-or-later
// Blenda - Copyright (C) 2026 the Blenda authors (see AUTHORS).
// Free software under the GNU Affero General Public License v3 or later; see LICENSE.
#include "PluginProcessor.h"

#include "PluginEditor.h"
#include "blenda/engine/Engines.h"

namespace blenda::desktop {

using namespace params;
using engine::Preset;

juce::File BlendaProcessor::defaultLibraryFolder() {
    // 1) Documents/Blenda/Library  2) a "Blenda Library" folder next to the plugin
    const auto home = juce::File::getSpecialLocation(juce::File::userDocumentsDirectory).getChildFile("Blenda");
    const auto docs = home.getChildFile("Library");
    if (docs.isDirectory()) return docs;
    if (home.getChildFile("Blenda Library").isDirectory()) return home.getChildFile("Blenda Library");   // as unzipped
    // unzipped one or two folders deeper (Windows "Extract All" adds a folder): Documents/Blenda/*/Blenda Library
    for (const auto& d : home.findChildFiles(juce::File::findDirectories, false))
        for (const auto& lib : { d.getChildFile("Blenda Library"), d.getChildFile("Blenda").getChildFile("Blenda Library") })
            if (lib.isDirectory()) return lib;
    const auto here = juce::File::getSpecialLocation(juce::File::currentExecutableFile).getParentDirectory();
    for (auto d = here; d.exists() && d != d.getParentDirectory(); d = d.getParentDirectory())
        if (d.getChildFile("Blenda Library").isDirectory()) return d.getChildFile("Blenda Library");
    return docs;
}

BlendaProcessor::BlendaProcessor()
    : AudioProcessor(BusesProperties().withOutput("Output", juce::AudioChannelSet::stereo(), true)) {
    host_ = std::make_unique<PluginHost>(synth_, *this);
    params_.reserve(size_t(kNumParams));
    for (int i = 0; i < kNumParams; ++i) {
        auto* p = new BlendaParameter(synth_.params(), i);
        params_.push_back(p);
        addParameter(p);
    }
    for (int m = 0; m < engine::Synth::kMacros; ++m) macroNames_[m] = engine::defaultMacroName(m);
    for (auto& c : layerCategory_) c = "Oscillators";
    events_.reserve(2048);
    synth_.setSampleBank(bank_.get());
    scanSoundPacks();
    // Blenda is a host for your own instruments: a slot plays only the plugin loaded into it
    synth_.setExternalOnly(true);
    host_->onChanged = [this] { if (onPresetChanged) onPresetChanged(); };
    rescanPatches();
    newPatch();
    startTimerHz(20);
}

BlendaProcessor::~BlendaProcessor() {
    stopTimer();
    host_.reset();
    loader_.removeAllJobs(true, 10000);
}

bool BlendaProcessor::isBusesLayoutSupported(const BusesLayout& layouts) const {
    const auto& out = layouts.getMainOutputChannelSet();
    return out == juce::AudioChannelSet::stereo() || out == juce::AudioChannelSet::mono();
}

void BlendaProcessor::prepareToPlay(double sampleRate, int samplesPerBlock) {
    synth_.prepare(sampleRate, std::max(32, samplesPerBlock));
    {
        const juce::SpinLock::ScopedLockType sl(previewLock_);
        preview_.prepare(sampleRate, std::max(32, samplesPerBlock));
        preview_.setSampleBank(bank_.get());
        previewL_.assign(size_t(std::max(32, samplesPerBlock)), 0.f);
        previewR_.assign(size_t(std::max(32, samplesPerBlock)), 0.f);
        previewOn_.reserve(16);
        previewOff_.reserve(16);
        previewActive_ = false;
    }
    host_->prepare(sampleRate, std::max(32, samplesPerBlock));
    keyboard_.reset();
    prepared_ = true;
}

void BlendaProcessor::processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi) {
    juce::ScopedNoDenormals noDenormals;
    const int n = buffer.getNumSamples();
    keyboard_.processNextMidiBuffer(midi, 0, n, true);   // the on-screen keyboard
    events_.clear();
    for (const auto meta : midi) {
        if (events_.size() >= events_.capacity()) break;   // never allocate here
        const auto m = meta.getMessage();
        const auto* raw = m.getRawData();
        if (m.getRawDataSize() < 2 || (raw[0] & 0xF0) == 0xF0) continue;
        events_.push_back({ std::clamp(meta.samplePosition, 0, n - 1), raw[0], raw[1], uint8_t(m.getRawDataSize() > 2 ? raw[2] : 0) });
    }
    double tempo = 0.0, ppq = 0.0;
    bool playing = false;
    if (auto* ph = getPlayHead())
        if (auto pos = ph->getPosition()) {
            if (auto bpm = pos->getBpm()) tempo = *bpm;
            if (auto q = pos->getPpqPosition()) ppq = *q;
            playing = pos->getIsPlaying();
        }
    hostTempo_.store(tempo > 0 ? tempo : double(synth_.params().global(Tempo)), std::memory_order_relaxed);
    updateBlend(n);
    float* L = buffer.getWritePointer(0);
    float* R = buffer.getNumChannels() > 1 ? buffer.getWritePointer(1) : nullptr;
    if (R) {
        synth_.process(L, R, n, events_.data(), int(events_.size()), tempo, ppq, playing);
    } else {   // mono output: render stereo into a scratch half of the buffer is not possible; mix down in place
        float tmp[1024];
        for (int done = 0; done < n; done += 1024) {
            const int m = std::min(1024, n - done);
            int first = 0, count = 0;
            while (first < int(events_.size()) && events_[size_t(first)].offset < done) ++first;
            while (first + count < int(events_.size()) && events_[size_t(first + count)].offset < done + m) ++count;
            for (int k = 0; k < count; ++k) events_[size_t(first + k)].offset -= done;
            synth_.process(L + done, tmp, m, events_.data() + first, count, tempo, ppq, playing);
            for (int i = 0; i < m; ++i) L[done + i] = 0.5f * (L[done + i] + tmp[i]);
        }
    }
    renderPreview(L, R, n);
    for (int c = 2; c < buffer.getNumChannels(); ++c) buffer.clear(c, 0, n);
    midi.clear();
}

// the blend: a position on the square sets each slot's share (bilinear: slot 1 top left, 2 top right,
// 3 bottom left, 4 bottom right), gliding there over Blend Glide
void BlendaProcessor::updateBlend(int n) noexcept {
    const auto& ps = synth_.params();
    float target[kNumLayers] = { 1.f, 1.f, 1.f, 1.f };
    if (ps.global(BlendOn) > 0.5f) {
        const float x = std::clamp(ps.global(BlendX) * 0.01f, 0.f, 1.f), y = std::clamp(ps.global(BlendY) * 0.01f, 0.f, 1.f);
        const float w[4] = { (1 - x) * (1 - y), x * (1 - y), (1 - x) * y, x * y };
        // equal-power-ish: the middle isn't quieter than a corner
        for (int l = 0; l < kNumLayers; ++l) target[l] = std::sqrt(w[l]);
    }
    const double sr = getSampleRate() > 0 ? getSampleRate() : 48000.0;
    const float glide = std::max(1.f, ps.global(BlendGlide)) * 0.001f;
    const float k = 1.f - std::exp(-float(n) / float(glide * sr));
    for (int l = 0; l < kNumLayers; ++l) {
        blendNow_[l] += (target[l] - blendNow_[l]) * k;
        blendShown_[l].store(blendNow_[l], std::memory_order_relaxed);
        if (auto* h = host_->hosted(l)) h->setBlend(blendNow_[l]);
        else synth_.setOwnGain(l, blendNow_[l]);
    }
}

void BlendaProcessor::renderPreview(float* L, float* R, int n) noexcept {
    if (previewStop_.exchange(false) && previewActive_) {
        const juce::SpinLock::ScopedTryLockType tl(previewLock_);
        if (tl.isLocked()) preview_.stopAllVoices();
        previewActive_ = false;
    }
    const bool start = previewStart_.load(std::memory_order_acquire);
    if (!start && !previewActive_) return;
    const juce::SpinLock::ScopedTryLockType tl(previewLock_);
    if (!tl.isLocked() || n > int(previewL_.size())) return;   // a sound is being loaded: skip this block
    const engine::MidiEvent* ev = nullptr;
    int nev = 0;
    if (previewStart_.exchange(false)) {
        preview_.stopAllVoices();
        previewActive_ = true;
        previewPos_ = 0;
        ev = previewOn_.data();
        nev = int(previewOn_.size());
    }
    engine::MidiEvent offs[16];
    if (previewPos_ < previewLen_ && previewPos_ + n >= previewLen_ && !ev) {   // release the notes
        nev = std::min(16, int(previewOff_.size()));
        for (int k = 0; k < nev; ++k) { offs[k] = previewOff_[size_t(k)]; offs[k].offset = std::clamp(previewLen_ - previewPos_, 0, n - 1); }
        ev = offs;
    }
    preview_.process(previewL_.data(), previewR_.data(), n, ev, nev, hostTempo_.load(std::memory_order_relaxed));
    constexpr float kGain = 0.7f;
    for (int i = 0; i < n; ++i) {
        L[i] += kGain * previewL_[size_t(i)];
        if (R) R[i] += kGain * previewR_[size_t(i)];
    }
    previewPos_ += n;
    if (previewPos_ > previewLen_ + previewTail_) { preview_.stopAllVoices(); previewActive_ = false; }
}

void BlendaProcessor::previewPreset(int index, bool wholeSound) {
    if (!prepared_ || index < 0 || index >= presets_.size()) return;
    const Preset& p = presets_[index].preset;
    const juce::String cat(p.category);
    const double sr = getSampleRate() > 0 ? getSampleRate() : 48000.0;
    {
        const juce::SpinLock::ScopedLockType sl(previewLock_);
        previewStart_.store(false);
        if (wholeSound) p.apply(preview_, bank_.get(), nullptr, false);
        else {
            p.applyLayer(preview_, bank_.get(), 0, 0, nullptr, false);
            for (int l = 1; l < kNumLayers; ++l) preview_.params().setLayer(l, On, 0.f);
        }
        preview_.params().setLayer(0, On, 1.f);
        // what to play: drums a short pattern of hits, bass a low note, leads / plucks a short line, else a chord
        previewOn_.clear();
        previewOff_.clear();
        auto note = [&](int key, int vel) {
            previewOn_.push_back({ 0, uint8_t(0x90), uint8_t(key), uint8_t(vel) });
            previewOff_.push_back({ 0, uint8_t(0x80), uint8_t(key), uint8_t(0) });
        };
        const juce::String c = cat.toLowerCase();
        if (c.contains("drum") || c.contains("perc")) { note(36, 110); note(42, 90); note(38, 100); }
        else if (c.contains("bass")) note(36, 105);
        else if (c.contains("lead") || c.contains("pluck") || c.contains("bell") || c.contains("mallet")) { note(72, 100); note(79, 90); }
        else { note(60, 95); note(64, 90); note(67, 90); }
        previewLen_ = int(sr * (c.contains("pad") || c.contains("string") || c.contains("choir") ? 1.6 : 1.0));
        previewTail_ = int(sr * 1.2);
    }
    // sample instruments are loaded in the background; the preview starts as soon as they are ready
    loader_.addJob([this] {
        engine::loadInstrumentsInUse(preview_, *bank_);
        previewStart_.store(true, std::memory_order_release);
    });
}

// ---------------------------------------------------------------- presets
void BlendaProcessor::afterLoad(const Preset& p, int index, bool waitForSamples) {
    currentPreset_ = index;
    presetName_ = p.name;
    presetCategory_ = p.category;
    for (int m = 0; m < engine::Synth::kMacros; ++m)
        macroNames_[m] = p.macroNames[m].empty() ? engine::defaultMacroName(m) : p.macroNames[m].c_str();
    for (int l = 0; l < kNumLayers; ++l) layerCategory_[l] = p.category;
    for (int l = 0; l < kNumLayers; ++l) nameLayer(l, synth_.params().layer(l, On) > 0.5f ? juce::String(p.name) : juce::String());
    for (int l = 0; l < kNumLayers; ++l) {   // a sample layer shows its instrument's own picture
        const int eng = int(synth_.params().layer(l, params::Engine) + 0.5f);
        const int src = int(synth_.params().layer(l, Source) + 0.5f);
        if (eng == engine::kSample && src < bank_->numInstruments()) layerCategory_[l] = bank_->instrument(src).category.c_str();
    }
    syncParamsToHost();
    if (waitForSamples) engine::loadInstrumentsInUse(synth_, *bank_);   // start-up and session restore: ready to play
    else queueInstrumentLoads();
    updateHostDisplay(ChangeDetails().withProgramChanged(true));
    if (onPresetChanged) onPresetChanged();
}

void BlendaProcessor::loadPreset(int index, bool waitForSamples) {
    if (index < 0 || index >= presets_.size()) return;
    const Preset& p = presets_[index].preset;
    p.apply(synth_, bank_.get(), nullptr, false);
    afterLoad(p, index, waitForSamples);
}

void BlendaProcessor::loadPresetIntoLayer(int index, int layer) {
    if (index < 0 || index >= presets_.size() || layer < 0 || layer >= kNumLayers) return;
    const Preset& p = presets_[index].preset;
    p.applyLayer(synth_, bank_.get(), 0, layer, nullptr, false);
    layerCategory_[layer] = p.category;
    nameLayer(layer, p.name);
    const int eng = int(synth_.params().layer(layer, params::Engine) + 0.5f), src = int(synth_.params().layer(layer, Source) + 0.5f);
    if (eng == engine::kSample && src < bank_->numInstruments()) layerCategory_[layer] = bank_->instrument(src).category.c_str();
    presetName_ = presetName_.endsWith(" *") ? presetName_ : presetName_ + " *";   // edited
    syncParamsToHost();
    queueInstrumentLoads();
    if (onPresetChanged) onPresetChanged();
}

void BlendaProcessor::initPreset() {
    Preset init;
    init.name = "Init";
    init.category = "Oscillators";
    init.apply(synth_, bank_.get(), nullptr, false);
    synth_.params().setLayer(0, FiltType, 0.f);
    afterLoad(init, -1);
}

juce::File BlendaProcessor::saveUserPreset(const juce::String& name, const juce::String& category) {
    Preset p = Preset::capture(synth_, bank_.get());
    p.name = name.toStdString();
    p.category = category.toStdString();
    p.author = "User";
    for (int m = 0; m < engine::Synth::kMacros; ++m) p.macroNames[m] = macroNames_[m].toStdString();
    auto f = presets_.saveUser(p);
    if (f.existsAsFile()) {
        presetName_ = name;
        presetCategory_ = category;
        currentPreset_ = presets_.find(category, name);
        if (onPresetChanged) onPresetChanged();
    }
    return f;
}

// ---------------------------------------------------------------- patches (your setups) and slot presets
juce::File BlendaProcessor::patchFolder() {
    auto d = juce::File::getSpecialLocation(juce::File::userDocumentsDirectory).getChildFile("Blenda").getChildFile("Patches");
    d.createDirectory();
    return d;
}

juce::File BlendaProcessor::slotFolder() {
    auto d = juce::File::getSpecialLocation(juce::File::userDocumentsDirectory).getChildFile("Blenda").getChildFile("Slot Presets");
    d.createDirectory();
    return d;
}

void BlendaProcessor::rescanPatches() {
    patches_ = patchFolder().findChildFiles(juce::File::findFiles, true, "*.blendapatch");
    patches_.sort();
}

std::vector<BlendaProcessor::SoundPack>& BlendaProcessor::soundPacks() {
    static std::vector<SoundPack> p;
    return p;
}

void BlendaProcessor::addSoundPack(const juce::String& name, const juce::File& presets, const juce::File& instruments) {
    if (!presets.isDirectory()) return;
    for (auto& p : soundPacks()) if (p.presets == presets) return;
    soundPacks().push_back({ name, presets, instruments });
}

void BlendaProcessor::scanSoundPacks() {
    juce::Array<juce::File> done { libraryFolder_ };
    for (auto& p : soundPacks())
        if (p.instruments.isDirectory() && !done.contains(p.instruments)) {
            done.add(p.instruments);
            bank_->scanLibrary(p.instruments.getFullPathName().toStdString());
        }
}

std::vector<BlendaProcessor::PackSound> BlendaProcessor::packSounds() const {
    std::vector<PackSound> out;
    for (auto& pack : soundPacks()) {
        const auto& name = pack.name;
        auto cats = pack.presets.findChildFiles(juce::File::findDirectories, false);
        cats.sort();
        for (auto& c : cats) {
            auto files = c.findChildFiles(juce::File::findFiles, false, "*.json");
            files.sort();
            for (auto& f : files) {
                // only sounds whose recordings are here (or that need none)
                const auto j = juce::JSON::parse(f);
                bool ok = true;
                if (auto* src = j["sources"].getDynamicObject())
                    for (auto& s : src->getProperties())
                        if (bank_->find(s.value.toString().toStdString()) < 0) ok = false;
                if (ok) out.push_back({ name, c.getFileName(), f.getFileNameWithoutExtension(), f });
            }
        }
    }
    return out;
}

bool BlendaProcessor::loadSoundIntoSlot(int layer, const juce::File& file) {
    Preset p;
    if (!p.parse(file.loadFileAsString().toStdString())) return false;
    host_->unload(layer);
    suspendProcessing(true);
    p.applyLayer(synth_, bank_.get(), 0, layer, nullptr, false);
    synth_.setOwnSound(layer, true);
    synth_.params().setLayer(layer, On, 1.f);
    suspendProcessing(false);
    layerSound_[layer] = file.getFileNameWithoutExtension();
    layerSoundKey_[layer] = int(synth_.params().layer(layer, params::Engine) + 0.5f) * 1000 + int(synth_.params().layer(layer, Source) + 0.5f);
    layerCategory_[layer] = file.getParentDirectory().getFileName();
    syncParamsToHost();
    queueInstrumentLoads();
    if (onPresetChanged) onPresetChanged();
    return true;
}

void BlendaProcessor::newPatch() {
    for (int l = 0; l < kNumLayers; ++l) host_->unload(l);
    Preset init;
    init.name = "New patch";
    init.category = "";
    init.apply(synth_, bank_.get(), nullptr, false);
    for (int l = 0; l < kNumLayers; ++l) synth_.params().setLayer(l, On, 1.f);
    currentPreset_ = -1;
    presetName_ = "New patch";
    presetCategory_ = "";
    for (int l = 0; l < kNumLayers; ++l) { layerSound_[l].clear(); layerCategory_[l].clear(); }
    syncParamsToHost();
    updateHostDisplay(ChangeDetails().withProgramChanged(true));
    if (onPresetChanged) onPresetChanged();
}

juce::File BlendaProcessor::savePatch(const juce::String& name, const juce::String& folder) {
    auto dir = folder.trim().isEmpty() ? patchFolder() : patchFolder().getChildFile(juce::File::createLegalFileName(folder.trim()));
    dir.createDirectory();
    auto f = dir.getChildFile(juce::File::createLegalFileName(name.trim()) + ".blendapatch");
    presetName_ = name.trim();
    presetCategory_ = folder.trim();
    juce::MemoryBlock mb;
    getStateInformation(mb);
    if (!f.replaceWithData(mb.getData(), mb.getSize())) return {};
    rescanPatches();
    currentPreset_ = patches_.indexOf(f);
    if (onPresetChanged) onPresetChanged();
    return f;
}

bool BlendaProcessor::loadPatch(const juce::File& f) {
    juce::MemoryBlock mb;
    if (!f.loadFileAsData(mb)) return false;
    setStateInformation(mb.getData(), int(mb.getSize()));
    presetName_ = f.getFileNameWithoutExtension();
    presetCategory_ = f.getParentDirectory() == patchFolder() ? juce::String() : f.getParentDirectory().getFileName();
    currentPreset_ = patches_.indexOf(f);
    updateHostDisplay(ChangeDetails().withProgramChanged(true));
    if (onPresetChanged) onPresetChanged();
    return true;
}

juce::File BlendaProcessor::saveSlot(int layer, const juce::String& name) {
    auto* h = host_->hosted(layer);
    if (!h) return {};
    juce::XmlElement root("BLENDASLOT");
    root.addChildElement(h->description().createXml().release());
    juce::MemoryBlock mb;
    h->plugin().getStateInformation(mb);
    root.setAttribute("state", mb.toBase64Encoding());
    auto* ps = root.createNewChildElement("PARAMS");
    for (int p = 0; p < kNumLayerParams; ++p)
        ps->setAttribute(juce::String(kLayerDefs[p].id).replaceCharacter('.', '_'), synth_.params().layer(layer, LayerParam(p)));
    auto f = slotFolder().getChildFile(juce::File::createLegalFileName(name.trim()) + ".blendaslot");
    return root.writeTo(f) ? f : juce::File();
}

bool BlendaProcessor::loadSlot(int layer, const juce::File& f) {
    auto xml = juce::XmlDocument::parse(f);
    if (!xml || !xml->hasTagName("BLENDASLOT")) return false;
    juce::PluginDescription d;
    auto* dx = xml->getChildByName("PLUGIN");
    if (!dx || !d.loadFromXml(*dx)) return false;
    for (const auto& k : host_->instruments())
        if (k.name == d.name && k.manufacturerName == d.manufacturerName) { d = k; break; }
    if (auto* ps = xml->getChildByName("PARAMS"))
        for (int p = 0; p < kNumLayerParams; ++p) {
            const auto id = juce::String(kLayerDefs[p].id).replaceCharacter('.', '_');
            if (ps->hasAttribute(id)) synth_.params().setLayer(layer, LayerParam(p), float(ps->getDoubleAttribute(id)));
        }
    juce::MemoryBlock state;
    state.fromBase64Encoding(xml->getStringAttribute("state"));
    juce::String error;
    const bool ok = host_->load(layer, d, error, &state);
    syncParamsToHost();
    return ok;
}

int BlendaProcessor::getNumPrograms() { return std::max(1, patches_.size()); }
void BlendaProcessor::setCurrentProgram(int index) { if (index >= 0 && index < patches_.size()) loadPatch(patches_[index]); }
const juce::String BlendaProcessor::getProgramName(int index) {
    return index >= 0 && index < patches_.size() ? patches_[index].getFileNameWithoutExtension() : juce::String("New patch");
}

void BlendaProcessor::nameLayer(int l, const juce::String& name) {
    layerSound_[l] = name;
    layerSoundKey_[l] = int(synth_.params().layer(l, params::Engine) + 0.5f) * 1000 + int(synth_.params().layer(l, Source) + 0.5f);
}

juce::String BlendaProcessor::layerName(int layer) const {
    if (host_->hosted(layer) || host_->missing(layer).isNotEmpty()) return layerTitle(layer);
    if (synth_.isExternalOnly() && !synth_.ownSound(layer)) return "Empty slot";
    const int key = int(synth_.params().layer(layer, params::Engine) + 0.5f) * 1000 + int(synth_.params().layer(layer, Source) + 0.5f);
    // once the instrument itself is changed on the INSTRUMENT page, the slot shows what it plays now
    return layerSound_[layer].isNotEmpty() && key == layerSoundKey_[layer] ? layerSound_[layer] : layerTitle(layer);
}

juce::String BlendaProcessor::layerTitle(int layer) const {
    if (auto* h = host_->hosted(layer)) return h->description().name;
    if (host_->missing(layer).isNotEmpty()) return "Missing: " + host_->missing(layer);
    const int eng = int(synth_.params().layer(layer, params::Engine) + 0.5f);
    const int src = int(synth_.params().layer(layer, Source) + 0.5f);
    if (eng == engine::kSample) return src < bank_->numInstruments() ? juce::String(bank_->instrument(src).name) : "(no instrument)";
    if (eng == engine::kGranular)
        return src < engine::numGrainTables() ? juce::String("Grains: ") + engine::grainTableName(src)
             : src - engine::numGrainTables() < bank_->numInstruments() ? "Grains: " + juce::String(bank_->instrument(src - engine::numGrainTables()).name)
                                                                         : juce::String("Granular");
    if (eng == engine::kMallet) {
        const int model = std::clamp(int(synth_.params().layer(layer, E1) * 0.01f * float(engine::numMalletModels())), 0, engine::numMalletModels() - 1);
        return juce::String("Mallet: ") + engine::malletModelName(model);
    }
    return kEngine[std::clamp(eng, 0, 7)] + juce::String(eng == 0 ? " Synth" : "");
}

bool BlendaProcessor::layerLoading(int layer) const {
    const int eng = int(synth_.params().layer(layer, params::Engine) + 0.5f), src = int(synth_.params().layer(layer, Source) + 0.5f);
    int inst = -1;
    if (eng == engine::kSample) inst = src;
    else if (eng == engine::kGranular && src >= engine::numGrainTables()) inst = src - engine::numGrainTables();
    return inst >= 0 && inst < bank_->numInstruments() && !bank_->ready(inst);
}

// ---------------------------------------------------------------- background work
void BlendaProcessor::queueInstrumentLoads() {
    bool needed = false;
    for (int l = 0; l < kNumLayers; ++l) needed = needed || (synth_.params().layer(l, On) > 0.5f && layerLoading(l));
    if (!needed || loadsPending_.load() > 0) return;
    ++loadsPending_;
    loader_.addJob([this] {
        engine::loadInstrumentsInUse(synth_, *bank_);
        --loadsPending_;
    });
}

void BlendaProcessor::syncParamsToHost() {
    for (auto* p : params_) p->syncFromStore();
}

void BlendaProcessor::timerCallback() {
    syncParamsToHost();          // macro or preset changes made by Blenda itself
    queueInstrumentLoads();      // a source picked in the interface or by automation
    if (host_) {                 // the hosts it runs in line other tracks up with your plugins' delay
        const int lat = host_->alignLatency();
        if (lat != getLatencySamples()) setLatencySamples(lat);
    }
}

void BlendaProcessor::setLibraryFolder(const juce::File& dir) {
    loader_.removeAllJobs(true, 30000);
    suspendProcessing(true);
    const Preset keep = Preset::capture(synth_, bank_.get());
    // a fresh bank: the old instruments' memory is released, indices are rebuilt from names
    bank_->~SampleBank();
    new (bank_.get()) engine::SampleBank();
    libraryFolder_ = dir;
    bank_->scanLibrary(dir.getFullPathName().toStdString());
    scanSoundPacks();
    keep.apply(synth_, bank_.get(), nullptr, false);
    suspendProcessing(false);
    queueInstrumentLoads();
    if (onPresetChanged) onPresetChanged();
}

// ---------------------------------------------------------------- session state
void BlendaProcessor::getStateInformation(juce::MemoryBlock& dest) {
    Preset p = Preset::capture(synth_, bank_.get());
    p.name = presetName_.toStdString();
    p.category = presetCategory_.toStdString();
    for (int m = 0; m < engine::Synth::kMacros; ++m) p.macroNames[m] = macroNames_[m].toStdString();
    juce::DynamicObject::Ptr root = new juce::DynamicObject();
    root->setProperty("blendaState", 1);
    root->setProperty("preset", juce::String(p.toJson()));
    root->setProperty("presetIndex", currentPreset_);
    juce::String layers;
    for (int l = 0; l < kNumLayers; ++l) layers << layerCategory_[l] << (l + 1 < kNumLayers ? "|" : "");
    root->setProperty("layerCategories", layers);
    juce::String names;
    for (int l = 0; l < kNumLayers; ++l) names << layerSound_[l] << "~" << layerSoundKey_[l] << (l + 1 < kNumLayers ? "|" : "");
    root->setProperty("layerSounds", names);
    juce::String own;
    for (int l = 0; l < kNumLayers; ++l) own << (synth_.ownSound(l) ? "1" : "0");
    root->setProperty("ownSounds", own);
    if (auto hosted = host_->saveState(); hosted->getNumChildElements() > 0)
        root->setProperty("hosted", hosted->toString(juce::XmlElement::TextFormat().singleLine().withoutHeader()));
    const juce::String json = juce::JSON::toString(juce::var(root.get()), true);
    dest.replaceAll(json.toRawUTF8(), json.getNumBytesAsUTF8());
}

void BlendaProcessor::setStateInformation(const void* data, int size) {
    const juce::var v = juce::JSON::parse(juce::String::fromUTF8(static_cast<const char*>(data), size));
    if (!v.isObject() || !v.hasProperty("preset")) return;
    Preset p;
    if (!p.parse(v["preset"].toString().toStdString())) return;
    p.apply(synth_, bank_.get(), nullptr, false);
    afterLoad(p, int(v.getProperty("presetIndex", -1)), true);
    juce::StringArray cats;
    cats.addTokens(v.getProperty("layerCategories", "").toString(), "|", "");
    for (int l = 0; l < kNumLayers && l < cats.size(); ++l) layerCategory_[l] = cats[l];
    juce::StringArray names;
    names.addTokens(v.getProperty("layerSounds", "").toString(), "|", "");
    for (int l = 0; l < kNumLayers && l < names.size(); ++l) {
        layerSound_[l] = names[l].upToLastOccurrenceOf("~", false, false);
        layerSoundKey_[l] = names[l].fromLastOccurrenceOf("~", false, false).getIntValue();
    }
    const auto hosted = juce::parseXML(v.getProperty("hosted", "").toString());
    host_->restoreState(hosted.get());
    const juce::String own = v.getProperty("ownSounds", "").toString();
    for (int l = 0; l < kNumLayers; ++l) synth_.setOwnSound(l, own[l] == '1' && host_->hosted(l) == nullptr);
    queueInstrumentLoads();
    if (onPresetChanged) onPresetChanged();
}

juce::AudioProcessorEditor* BlendaProcessor::createEditor() { return new BlendaEditor(*this); }

} // namespace blenda::desktop

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new blenda::desktop::BlendaProcessor(); }

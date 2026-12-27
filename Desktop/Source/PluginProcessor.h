// SPDX-License-Identifier: AGPL-3.0-or-later
// Blenda - Copyright (C) 2026 the Blenda authors (see AUTHORS).
// Free software under the GNU Affero General Public License v3 or later; see LICENSE.
//
// The plugin: Blenda's synth, the sample library, presets, host parameters and session state.
// Threads: the audio thread only renders. Preset loads set parameters immediately and load sample
// instruments on a background thread (a layer whose instrument is still loading is silent until it is ready).
// The library folder is rescanned only with processing suspended.
#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_audio_utils/juce_audio_utils.h>

#include "BlendaParameter.h"
#include "PluginHost.h"
#include "PresetLibrary.h"
#include "blenda/engine/Preset.h"
#include "blenda/engine/SampleBank.h"
#include "blenda/engine/Synth.h"

namespace blenda::desktop {

class BlendaProcessor final : public juce::AudioProcessor, private juce::Timer {
public:
    BlendaProcessor();
    ~BlendaProcessor() override;

    // ---- AudioProcessor
    void prepareToPlay(double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported(const BusesLayout& layouts) const override;
    void processBlock(juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }
    const juce::String getName() const override { return "Blenda"; }
    bool acceptsMidi() const override { return true; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 4.0; }
    int getNumPrograms() override;
    int getCurrentProgram() override { return std::max(0, currentPreset_); }
    void setCurrentProgram(int index) override;
    const juce::String getProgramName(int index) override;
    void changeProgramName(int, const juce::String&) override {}
    void getStateInformation(juce::MemoryBlock& destData) override;
    void setStateInformation(const void* data, int sizeInBytes) override;

    // ---- Blenda (message thread unless noted)
    engine::Synth& synth() noexcept { return synth_; }
    engine::SampleBank& bank() noexcept { return *bank_; }
    PresetLibrary& presets() noexcept { return presets_; }
    BlendaParameter* param(int flatIndex) const noexcept { return params_[size_t(flatIndex)]; }
    BlendaParameter* layerParam(int layer, params::LayerParam p) const noexcept { return param(params::layerIndex(layer, p)); }
    BlendaParameter* globalParam(params::GlobalParam p) const noexcept { return param(params::globalIndex(p)); }
    juce::MidiKeyboardState& keyboard() noexcept { return keyboard_; }

    void loadPreset(int libraryIndex, bool waitForSamples = false);   // the whole sound
    void loadPresetIntoLayer(int libraryIndex, int layer); // the preset's first layer into one layer
    // Plays a short preview of a sound (a chord, a bass note or a drum pattern, by category) through a separate
    // preview synth mixed into the output; the loaded layers are not touched. wholeSound = all its layers.
    void previewPreset(int libraryIndex, bool wholeSound);
    void stopPreview() noexcept { previewStop_.store(true); }
    void initPreset();
    juce::File saveUserPreset(const juce::String& name, const juce::String& category);
    int currentPreset() const noexcept { return currentPreset_; }
    juce::String presetName() const { return presetName_; }
    juce::String presetCategory() const { return presetCategory_; }
    juce::String macroName(int m) const { return macroNames_[m]; }
    juce::String layerCategory(int layer) const { return layerCategory_[layer]; }   // for the layer's picture
    juce::String layerTitle(int layer) const;                                       // the instrument / engine it plays
    juce::String layerName(int layer) const;   // the sound loaded into the slot (preset name), else layerTitle
    bool layerLoading(int layer) const;                                             // sample instrument not ready

    juce::File libraryFolder() const { return libraryFolder_; }
    void setLibraryFolder(const juce::File& dir);   // rescans (processing briefly suspended)
    static juce::File defaultLibraryFolder();
    double hostTempo() const noexcept { return hostTempo_.load(std::memory_order_relaxed); }
    PluginHost& pluginHost() noexcept { return *host_; }   // your VST3 instruments as layer sources

    std::function<void()> onPresetChanged;   // the editor refreshes names, macros, pictures

    // ---- patches: a whole setup (the four slots' plugins and their settings, Blenda's mix, blend, effects,
    // sequencer) saved in Documents/Blenda/Patches; slot presets: one slot's plugin and settings
    static juce::File patchFolder();
    static juce::File slotFolder();
    void rescanPatches();
    const juce::Array<juce::File>& patches() const noexcept { return patches_; }
    void newPatch();                                                 // four empty slots
    juce::File savePatch(const juce::String& name, const juce::String& folder);
    bool loadPatch(const juce::File&);
    juce::File saveSlot(int layer, const juce::String& name);
    bool loadSlot(int layer, const juce::File&);
    // ---- sound packs: the host app's own instruments (Roomtone's), playable in a slot in place of a plugin.
    // A pack: <presets>/<Category>/*.json and the recordings they play, <instruments>/<Category>/*.sfz.
    // Add them before creating the processor.
    struct PackSound { juce::String pack, category, name; juce::File file; };
    struct SoundPack { juce::String name; juce::File presets, instruments; };
    static void addSoundPack(const juce::String& name, const juce::File& presets, const juce::File& instruments);
    static std::vector<SoundPack>& soundPacks();
    std::vector<PackSound> packSounds() const;
    bool loadSoundIntoSlot(int layer, const juce::File& presetFile);
    bool slotHasSound(int layer) const noexcept { return synth_.ownSound(layer); }
    float blendShare(int layer) const noexcept { return blendShown_[layer].load(std::memory_order_relaxed); }

    static constexpr int kPreviewSamplesMax = 8192;

private:
    // ---- preview (sound auditioning in the browsers)
    engine::Synth preview_;
    juce::SpinLock previewLock_;             // message thread holds it while loading a sound; audio thread only tries
    std::vector<engine::MidiEvent> previewOn_, previewOff_;   // filled on the message thread under the lock
    int previewPos_ = 0, previewLen_ = 0, previewTail_ = 0;   // audio thread
    bool previewActive_ = false;                              // audio thread
    std::atomic<bool> previewStart_ { false }, previewStop_ { false };
    std::vector<float> previewL_, previewR_;
    void renderPreview(float* L, float* R, int n) noexcept;

    void timerCallback() override;          // host/interface sync and background instrument loading
    void updateBlend(int n) noexcept;
    float blendNow_[params::kNumLayers] = { 1.f, 1.f, 1.f, 1.f };
    std::atomic<float> blendShown_[params::kNumLayers] { 1.f, 1.f, 1.f, 1.f };
    juce::Array<juce::File> patches_;
    void syncParamsToHost();
    void queueInstrumentLoads();
    void scanSoundPacks();
    void afterLoad(const engine::Preset& p, int index, bool waitForSamples = false);

    engine::Synth synth_;
    std::unique_ptr<engine::SampleBank> bank_ { std::make_unique<engine::SampleBank>() };
    PresetLibrary presets_;
    std::vector<BlendaParameter*> params_;
    juce::MidiKeyboardState keyboard_;
    std::vector<engine::MidiEvent> events_;
    juce::ThreadPool loader_ { 1 };
    std::atomic<int> loadsPending_ { 0 };
    juce::File libraryFolder_;
    int currentPreset_ = -1;
    juce::String presetName_ { "Init" }, presetCategory_ { "Oscillators" };
    juce::String macroNames_[engine::Synth::kMacros];
    juce::String layerCategory_[params::kNumLayers];
    juce::String layerSound_[params::kNumLayers];      // name of the sound loaded into each slot
    int layerSoundKey_[params::kNumLayers] = {};       // engine*1000+source when it was loaded (changed = edited)
    void nameLayer(int layer, const juce::String& name);
    std::atomic<double> hostTempo_ { 120.0 };
    bool prepared_ = false;
    std::unique_ptr<PluginHost> host_;   // declared after synth_: closed first
};

} // namespace blenda::desktop

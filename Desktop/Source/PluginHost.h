// SPDX-License-Identifier: AGPL-3.0-or-later
// Blenda - Copyright (C) 2026 the Blenda authors (see AUTHORS).
// Free software under the GNU Affero General Public License v3 or later; see LICENSE.
//
// Your own VST3 instruments inside Blenda (desktop only). Any of the four layers can use a hosted plugin as
// its sound source instead of Blenda's voices; the layer's key/velocity zone, transpose, arpeggiator, EQ,
// effects, volume and pan still apply. The plugin list is scanned from the standard VST3 folders plus any
// folders you add, and kept between sessions. Hosted plugins and their settings are saved in the session.
#pragma once

#include <juce_audio_processors/juce_audio_processors.h>

#include "blenda/engine/External.h"
#include "blenda/engine/Synth.h"

#include <array>
#include <functional>
#include <memory>

namespace blenda::desktop {

// One hosted plugin instance driven by a layer (audio thread calls only, apart from construction).
class HostedInstrument final : public engine::ExternalSource {
public:
    HostedInstrument(std::unique_ptr<juce::AudioPluginInstance> p, juce::PluginDescription d);
    ~HostedInstrument() override;
    void prepare(double sampleRate, int maxBlock);   // message thread, processing suspended

    juce::AudioPluginInstance& plugin() noexcept { return *plugin_; }
    const juce::PluginDescription& description() const noexcept { return desc_; }

    void noteOn(int note, float velocity) noexcept override;
    void noteOff(int note) noexcept override;
    void controller(int cc, float value) noexcept override;
    void pitchBend(float bend) noexcept override;
    void allNotesOff() noexcept override;
    void render(float* L, float* R, int n) noexcept override;

private:
    std::unique_ptr<juce::AudioPluginInstance> plugin_;
    juce::PluginDescription desc_;
    juce::AudioBuffer<float> buffer_;
    juce::MidiBuffer midi_;
    int maxBlock_ = 0;
    bool prepared_ = false;
};

class PluginHost {
public:
    explicit PluginHost(engine::Synth& synth, juce::AudioProcessor& owner);
    ~PluginHost();

    // ---- plugin list (message thread)
    juce::Array<juce::PluginDescription> instruments() const;   // scanned VST3 instruments (not Blenda itself)
    juce::StringArray searchFolders() const;                    // standard VST3 folders + your own
    void addFolder(const juce::File& dir);
    void removeFolder(const juce::String& path);
    void startScan(std::function<void()> onFinished);           // background; the list updates as it goes
    bool scanning() const noexcept { return scanning_.load(); }
    juce::String scanStatus() const;
    juce::StringArray failedFiles() const;                      // plugins that could not be read during the last scan

    // ---- layers (message thread)
    bool load(int layer, const juce::PluginDescription& d, juce::String& error, const juce::MemoryBlock* state = nullptr);
    void unload(int layer);
    HostedInstrument* hosted(int layer) const noexcept { return slots_[size_t(layer)].get(); }
    juce::String missing(int layer) const { return missingName_[size_t(layer)]; }   // saved plugin not installed
    void prepare(double sampleRate, int maxBlock);

    // ---- session state
    std::unique_ptr<juce::XmlElement> saveState() const;
    void restoreState(const juce::XmlElement* xml);   // nullptr = no hosted plugins in this session

    std::function<void()> onChanged;           // the interface refreshes
    std::function<void(int)> beforeRemove;     // a layer's plugin is about to close (its window must close first)

    static juce::File settingsFolder();   // where the plugin list is kept

private:
    class Scanner;
    void saveSettings() const;
    void loadSettings();

    engine::Synth& synth_;
    juce::AudioProcessor& owner_;
    juce::AudioPluginFormatManager formats_;
    juce::KnownPluginList known_;
    juce::StringArray extraFolders_;
    std::array<std::unique_ptr<HostedInstrument>, 4> slots_;
    std::array<juce::String, 4> missingName_;
    std::array<std::unique_ptr<juce::XmlElement>, 4> missingXml_;   // kept so a missing plugin is not lost on save
    std::unique_ptr<Scanner> scanner_;
    std::atomic<bool> scanning_ { false };
    double sampleRate_ = 48000.0;
    int maxBlock_ = 512;
    mutable juce::CriticalSection statusLock_;
    juce::String status_;
    juce::StringArray failed_;
};

} // namespace blenda::desktop

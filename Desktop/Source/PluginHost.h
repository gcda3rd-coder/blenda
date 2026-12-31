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
#include <atomic>
#include <functional>
#include <memory>
#include <vector>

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
    void setBlend(float g) noexcept { blend_.store(g, std::memory_order_relaxed); }   // this slot's share (0..1)
    int latency() const noexcept { return plugin_ ? std::max(0, plugin_->getLatencySamples()) : 0; }
    // lines this slot up with the slowest one: its output waits (alignTo - its own delay) samples
    void alignTo(int samples) noexcept { alignTo_.store(std::max(0, samples), std::memory_order_relaxed); }

private:
    std::atomic<float> blend_ { 1.f };
    std::atomic<int> alignTo_ { 0 };
    std::vector<float> delayL_, delayR_;   // the alignment delay
    int delayPos_ = 0, delayNow_ = 0;
    float gain_ = 1.f;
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
    // opens a plugin without blocking (AUv3 must be); done gets called on the message thread
    void loadAsync(int layer, const juce::PluginDescription& d, const juce::MemoryBlock* state, std::function<void(bool, juce::String)> done);
    // favourites and recently used (kept with the plugin list)
    bool isFavourite(const juce::PluginDescription&) const;
    void setFavourite(const juce::PluginDescription&, bool);
    juce::Array<juce::PluginDescription> recentInstruments() const;
    static juce::String idOf(const juce::PluginDescription&);
    void unload(int layer);
    HostedInstrument* hosted(int layer) const noexcept { return slots_[size_t(layer)].get(); }
    // the delay the hosted plugins add (the slowest one, in samples); the others are lined up to it
    int alignLatency() noexcept {
        int m = 0;
        for (auto& sl : slots_) if (sl) m = std::max(m, sl->latency());
        for (auto& sl : slots_) if (sl) sl->alignTo(m);
        return m;
    }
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
    bool install(int layer, std::unique_ptr<juce::AudioPluginInstance>, const juce::PluginDescription&, const juce::MemoryBlock* state);
    void noteRecent(const juce::PluginDescription&);
    juce::StringArray favourites_, recent_;
    std::shared_ptr<int> alive_ = std::make_shared<int>(0);
    void saveSettings() const;
    void loadSettings();

    engine::Synth& synth_;
    juce::AudioProcessor& owner_;
    juce::AudioPluginFormatManager formats_;
    mutable juce::KnownPluginList known_;
    mutable juce::Time listTime_;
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

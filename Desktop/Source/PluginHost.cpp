// SPDX-License-Identifier: AGPL-3.0-or-later
// Blenda - Copyright (C) 2026 the Blenda authors (see AUTHORS).
// Free software under the GNU Affero General Public License v3 or later; see LICENSE.
#include "PluginHost.h"

namespace blenda::desktop {

// ============================================================ HostedInstrument
HostedInstrument::HostedInstrument(std::unique_ptr<juce::AudioPluginInstance> p, juce::PluginDescription d)
    : plugin_(std::move(p)), desc_(std::move(d)) {}

HostedInstrument::~HostedInstrument() {
    if (plugin_ && prepared_) plugin_->releaseResources();
}

void HostedInstrument::prepare(double sampleRate, int maxBlock) {
    maxBlock_ = std::max(32, maxBlock);
    // stereo out if the plugin offers it; any inputs are fed silence
    plugin_->enableAllBuses();
    plugin_->setRateAndBufferSizeDetails(sampleRate, maxBlock_);
    if (prepared_) plugin_->releaseResources();
    plugin_->prepareToPlay(sampleRate, maxBlock_);
    prepared_ = true;
    const int ch = std::max({ 2, plugin_->getTotalNumInputChannels(), plugin_->getTotalNumOutputChannels() });
    buffer_.setSize(ch, maxBlock_, false, true, false);
    midi_.ensureSize(4096);
    delayL_.assign(size_t(sampleRate * 1.0) + 8, 0.f);   // up to a second of alignment
    delayR_.assign(delayL_.size(), 0.f);
    delayPos_ = 0;
}

void HostedInstrument::noteOn(int note, float velocity) noexcept {
    midi_.addEvent(juce::MidiMessage::noteOn(1, note, juce::jlimit(0.f, 1.f, velocity)), 0);
}

void HostedInstrument::noteOff(int note) noexcept { midi_.addEvent(juce::MidiMessage::noteOff(1, note), 0); }

void HostedInstrument::controller(int cc, float value) noexcept {
    midi_.addEvent(juce::MidiMessage::controllerEvent(1, cc, juce::jlimit(0, 127, int(value * 127.f + 0.5f))), 0);
}

void HostedInstrument::pitchBend(float bend) noexcept {
    midi_.addEvent(juce::MidiMessage::pitchWheel(1, juce::jlimit(0, 16383, int((bend + 1.f) * 8192.f))), 0);
}

void HostedInstrument::allNotesOff() noexcept {
    midi_.addEvent(juce::MidiMessage::controllerEvent(1, 64, 0), 0);
    midi_.addEvent(juce::MidiMessage::allNotesOff(1), 0);
}

void HostedInstrument::render(float* L, float* R, int n) noexcept {
    if (!prepared_) return;
    int done = 0;
    while (done < n) {
        const int chunk = std::min(n - done, maxBlock_);
        juce::AudioBuffer<float> view(buffer_.getArrayOfWritePointers(), buffer_.getNumChannels(), chunk);
        view.clear();
        plugin_->processBlock(view, midi_);
        midi_.clear();
        const int outs = plugin_->getTotalNumOutputChannels();
        if (outs >= 1) {
            const float* l = view.getReadPointer(0);
            const float* r = view.getReadPointer(outs >= 2 ? 1 : 0);
            // the blend: this slot's share of the mix, gliding to its target
            const float target = blend_.load(std::memory_order_relaxed);
            const float step = (target - gain_) / float(std::max(1, chunk));
            // lined up with the slowest hosted plugin: this one's sound waits the difference
            const int want = delayL_.empty() ? 0 : std::min(int(delayL_.size()) - 1, std::max(0, alignTo_.load(std::memory_order_relaxed) - latency()));
            if (want != delayNow_) { std::fill(delayL_.begin(), delayL_.end(), 0.f); std::fill(delayR_.begin(), delayR_.end(), 0.f); delayNow_ = want; }
            const int size = int(delayL_.size());
            for (int i = 0; i < chunk; ++i) {
                gain_ += step;
                float a = l[i], b = r[i];
                if (delayNow_ > 0) {
                    const int rd = (delayPos_ - delayNow_ + size) % size;
                    delayL_[size_t(delayPos_)] = a; delayR_[size_t(delayPos_)] = b;
                    a = delayL_[size_t(rd)]; b = delayR_[size_t(rd)];
                    delayPos_ = (delayPos_ + 1) % size;
                }
                L[done + i] += a * gain_; R[done + i] += b * gain_;
            }
            gain_ = target;
        }
        done += chunk;
    }
}

// ============================================================ scanning
class PluginHost::Scanner final : public juce::Thread {
public:
    Scanner(PluginHost& h, std::function<void()> done) : juce::Thread("Blenda plugin scan"), host_(h), done_(std::move(done)) {}
    ~Scanner() override { stopThread(60000); }

    void run() override {
        juce::StringArray failed;
        for (auto* format : host_.formats_.getFormats()) {
            juce::FileSearchPath path;
            for (const auto& f : host_.searchFolders()) path.add(juce::File(f));
            // a plugin that crashes the scan is remembered here and skipped next time
            const auto pedal = PluginHost::settingsFolder().getChildFile("scan-in-progress.txt");
            juce::PluginDirectoryScanner scanner(host_.known_, *format, path, true, pedal, false);
            juce::String name;
            while (!threadShouldExit()) {
                {
                    const juce::ScopedLock sl(host_.statusLock_);
                    host_.status_ = "Scanning " + scanner.getNextPluginFileThatWillBeScanned() + " ("
                                    + juce::String(juce::roundToInt(scanner.getProgress() * 100.f)) + "%)";
                }
                if (!scanner.scanNextFile(true, name)) break;
            }
            failed.addArray(scanner.getFailedFiles());
        }
        {
            const juce::ScopedLock sl(host_.statusLock_);
            host_.failed_ = failed;
            host_.status_ = "Found " + juce::String(host_.instruments().size()) + " instrument(s)"
                            + (failed.isEmpty() ? juce::String() : ", " + juce::String(failed.size()) + " could not be read");
        }
        host_.scanning_ = false;
        juce::MessageManager::callAsync([this] {
            host_.saveSettings();
            if (done_) done_();
            if (host_.onChanged) host_.onChanged();
        });
    }

private:
    PluginHost& host_;
    std::function<void()> done_;
};

// ============================================================ PluginHost
PluginHost::PluginHost(engine::Synth& synth, juce::AudioProcessor& owner) : synth_(synth), owner_(owner) {
    juce::addDefaultFormatsToManager(formats_);   // VST3 on Windows/Mac, AU/AUv3 on Mac and iPad
    loadSettings();
}

PluginHost::~PluginHost() {
    alive_.reset();
    scanner_.reset();
    for (int l = 0; l < 4; ++l) synth_.setExternal(l, nullptr);
}

juce::File PluginHost::settingsFolder() {
    auto dir = juce::File::getSpecialLocation(juce::File::userApplicationDataDirectory).getChildFile("Blenda");
    dir.createDirectory();
    return dir;
}

void PluginHost::loadSettings() {
    if (auto xml = juce::XmlDocument::parse(settingsFolder().getChildFile("plugins.xml"))) {
        if (auto* list = xml->getChildByName("KNOWNPLUGINS")) known_.recreateFromXml(*list);
        if (auto* folders = xml->getChildByName("FOLDERS"))
            for (auto* f : folders->getChildIterator()) extraFolders_.addIfNotAlreadyThere(f->getStringAttribute("path"));
        if (auto* fav = xml->getChildByName("FAVOURITES"))
            for (auto* f : fav->getChildIterator()) favourites_.addIfNotAlreadyThere(f->getStringAttribute("id"));
        if (auto* rec = xml->getChildByName("RECENT"))
            for (auto* f : rec->getChildIterator()) recent_.add(f->getStringAttribute("id"));
    }
}

void PluginHost::saveSettings() const {
    juce::XmlElement root("BLENDAPLUGINS");
    // the list is shared (Roomtone scans into it too): keep what another app found since this one read it
    juce::KnownPluginList merged;
    if (auto xml = juce::XmlDocument::parse(settingsFolder().getChildFile("plugins.xml")))
        if (auto* list = xml->getChildByName("KNOWNPLUGINS")) merged.recreateFromXml(*list);
    for (const auto& d : known_.getTypes()) merged.addType(d);
    if (auto list = merged.createXml()) root.addChildElement(list.release());
    auto* folders = root.createNewChildElement("FOLDERS");
    for (const auto& f : extraFolders_) folders->createNewChildElement("FOLDER")->setAttribute("path", f);
    auto* fav = root.createNewChildElement("FAVOURITES");
    for (const auto& f : favourites_) fav->createNewChildElement("P")->setAttribute("id", f);
    auto* rec = root.createNewChildElement("RECENT");
    for (const auto& f : recent_) rec->createNewChildElement("P")->setAttribute("id", f);
    root.writeTo(settingsFolder().getChildFile("plugins.xml"));
}

juce::Array<juce::PluginDescription> PluginHost::instruments() const {
    // pick up plug-ins another app (Roomtone) scanned since
    const auto file = settingsFolder().getChildFile("plugins.xml");
    if (!scanning_ && file.getLastModificationTime() != listTime_) {
        listTime_ = file.getLastModificationTime();
        if (auto xml = juce::XmlDocument::parse(file))
            if (auto* list = xml->getChildByName("KNOWNPLUGINS")) {
                juce::KnownPluginList other;
                other.recreateFromXml(*list);
                for (const auto& d : other.getTypes()) known_.addType(d);
            }
    }
    juce::Array<juce::PluginDescription> out;
    for (const auto& d : known_.getTypes())
        if (d.isInstrument && !d.name.equalsIgnoreCase("Blenda"))   // never Blenda inside Blenda
            out.add(d);
    std::sort(out.begin(), out.end(), [](const auto& a, const auto& b) {
        return a.manufacturerName.compareIgnoreCase(b.manufacturerName) < 0
               || (a.manufacturerName.equalsIgnoreCase(b.manufacturerName) && a.name.compareIgnoreCase(b.name) < 0);
    });
    return out;
}

juce::String PluginHost::idOf(const juce::PluginDescription& d) { return d.createIdentifierString(); }
bool PluginHost::isFavourite(const juce::PluginDescription& d) const { return favourites_.contains(idOf(d)); }
void PluginHost::setFavourite(const juce::PluginDescription& d, bool f) {
    if (f) favourites_.addIfNotAlreadyThere(idOf(d)); else favourites_.removeString(idOf(d));
    saveSettings();
}
juce::Array<juce::PluginDescription> PluginHost::recentInstruments() const {
    juce::Array<juce::PluginDescription> out;
    const auto all = instruments();
    for (const auto& id : recent_)
        for (const auto& d : all) if (idOf(d) == id) { out.add(d); break; }
    return out;
}
void PluginHost::noteRecent(const juce::PluginDescription& d) {
    recent_.removeString(idOf(d));
    recent_.insert(0, idOf(d));
    while (recent_.size() > 12) recent_.remove(recent_.size() - 1);
    saveSettings();
}

juce::StringArray PluginHost::searchFolders() const {
    juce::StringArray out;
    for (auto* format : formats_.getFormats()) {
        const auto def = format->getDefaultLocationsToSearch();
        for (int i = 0; i < def.getNumPaths(); ++i) out.addIfNotAlreadyThere(def[i].getFullPathName());
    }
    for (const auto& f : extraFolders_) out.addIfNotAlreadyThere(f);
    return out;
}

void PluginHost::addFolder(const juce::File& dir) {
    if (dir.isDirectory()) { extraFolders_.addIfNotAlreadyThere(dir.getFullPathName()); saveSettings(); }
}

void PluginHost::removeFolder(const juce::String& path) {
    extraFolders_.removeString(path);
    saveSettings();
}

void PluginHost::startScan(std::function<void()> onFinished) {
    if (scanning_.load()) return;
    scanner_.reset();
    scanning_ = true;
    {
        const juce::ScopedLock sl(statusLock_);
        status_ = "Scanning...";
    }
    scanner_ = std::make_unique<Scanner>(*this, std::move(onFinished));
    scanner_->startThread();
}

juce::String PluginHost::scanStatus() const {
    const juce::ScopedLock sl(statusLock_);
    return status_;
}

juce::StringArray PluginHost::failedFiles() const {
    const juce::ScopedLock sl(statusLock_);
    return failed_;
}

void PluginHost::prepare(double sampleRate, int maxBlock) {
    sampleRate_ = sampleRate;
    maxBlock_ = std::max(32, maxBlock);
    for (auto& s : slots_)
        if (s) s->prepare(sampleRate_, maxBlock_);
}

bool PluginHost::load(int layer, const juce::PluginDescription& d, juce::String& error, const juce::MemoryBlock* state) {
    if (layer < 0 || layer >= 4) { error = "no such layer"; return false; }
    if (d.name.equalsIgnoreCase("Blenda")) { error = "Blenda cannot be loaded inside itself."; return false; }
    bool async = false;
    for (auto* f : formats_.getFormats())
        if (f->getName() == d.pluginFormatName) async = f->requiresUnblockedMessageThreadDuringCreation(d);
    if (async) {   // AUv3 (iPad, Mac): opened in the background
        loadAsync(layer, d, state, nullptr);
        return true;
    }
    auto instance = formats_.createPluginInstance(d, sampleRate_, maxBlock_, error);
    if (!instance) {
        if (error.isEmpty()) error = "The plugin could not be opened.";
        return false;
    }
    return install(layer, std::move(instance), d, state);
}

void PluginHost::loadAsync(int layer, const juce::PluginDescription& d, const juce::MemoryBlock* state,
                           std::function<void(bool, juce::String)> done) {
    auto st = std::make_shared<juce::MemoryBlock>(state ? *state : juce::MemoryBlock());
    std::weak_ptr<int> alive = alive_;
    formats_.createPluginInstanceAsync(d, sampleRate_, maxBlock_,
        [this, layer, d, st, done, alive](std::unique_ptr<juce::AudioPluginInstance> instance, const juce::String& err) {
            if (alive.expired()) return;
            const bool ok = instance != nullptr && install(layer, std::move(instance), d, st->getSize() > 0 ? st.get() : nullptr);
            if (!ok) {
                missingName_[size_t(layer)] = d.name + (err.isNotEmpty() ? " (" + err + ")" : juce::String());
                if (onChanged) onChanged();
            }
            if (done) done(ok, err);
        });
}

bool PluginHost::install(int layer, std::unique_ptr<juce::AudioPluginInstance> instance, const juce::PluginDescription& d,
                         const juce::MemoryBlock* state) {
    noteRecent(d);
    auto hosted = std::make_unique<HostedInstrument>(std::move(instance), d);
    if (state != nullptr && state->getSize() > 0)
        hosted->plugin().setStateInformation(state->getData(), int(state->getSize()));
    hosted->prepare(sampleRate_, maxBlock_);
    if (slots_[size_t(layer)] && beforeRemove) beforeRemove(layer);
    std::unique_ptr<HostedInstrument> old;
    owner_.suspendProcessing(true);   // the audio thread is not rendering while the layer's source changes
    synth_.setExternal(layer, hosted.get());
    synth_.setOwnSound(layer, false);
    old = std::move(slots_[size_t(layer)]);
    slots_[size_t(layer)] = std::move(hosted);
    owner_.suspendProcessing(false);
    missingName_[size_t(layer)].clear();
    missingXml_[size_t(layer)].reset();
    old.reset();   // closed outside the audio lock
    if (onChanged) onChanged();
    return true;
}

void PluginHost::unload(int layer) {
    if (slots_[size_t(layer)] && beforeRemove) beforeRemove(layer);
    std::unique_ptr<HostedInstrument> old;
    owner_.suspendProcessing(true);
    synth_.setExternal(layer, nullptr);
    synth_.setOwnSound(layer, false);
    old = std::move(slots_[size_t(layer)]);
    owner_.suspendProcessing(false);
    missingName_[size_t(layer)].clear();
    missingXml_[size_t(layer)].reset();
    old.reset();
    if (onChanged) onChanged();
}

std::unique_ptr<juce::XmlElement> PluginHost::saveState() const {
    auto root = std::make_unique<juce::XmlElement>("HOSTED");
    for (int l = 0; l < 4; ++l) {
        if (auto* h = slots_[size_t(l)].get()) {
            auto* e = root->createNewChildElement("LAYER");
            e->setAttribute("index", l);
            e->addChildElement(h->description().createXml().release());
            juce::MemoryBlock mb;
            h->plugin().getStateInformation(mb);
            e->setAttribute("state", mb.toBase64Encoding());
        } else if (missingXml_[size_t(l)]) {   // keep a plugin that is not installed on this computer
            root->addChildElement(new juce::XmlElement(*missingXml_[size_t(l)]));
        }
    }
    return root;
}

void PluginHost::restoreState(const juce::XmlElement* xml) {
    for (int l = 0; l < 4; ++l)
        if (slots_[size_t(l)] || missingXml_[size_t(l)]) unload(l);
    if (xml == nullptr) return;
    for (auto* e : xml->getChildWithTagNameIterator("LAYER")) {
        const int l = e->getIntAttribute("index", -1);
        if (l < 0 || l >= 4) continue;
        juce::PluginDescription d;
        auto* dx = e->getChildByName("PLUGIN");
        if (dx == nullptr || !d.loadFromXml(*dx)) continue;
        // match an installed copy (its file may be in a different folder on this computer)
        for (const auto& k : known_.getTypes())
            if (k.isDuplicateOf(d) || (k.name == d.name && k.manufacturerName == d.manufacturerName)) { d = k; break; }
        juce::MemoryBlock state;
        state.fromBase64Encoding(e->getStringAttribute("state"));
        juce::String error;
        if (!load(l, d, error, &state)) {
            missingName_[size_t(l)] = d.name + (d.manufacturerName.isNotEmpty() ? " (" + d.manufacturerName + ")" : juce::String());
            missingXml_[size_t(l)] = std::make_unique<juce::XmlElement>(*e);
        }
    }
    if (onChanged) onChanged();
}

} // namespace blenda::desktop

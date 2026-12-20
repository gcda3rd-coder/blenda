// SPDX-License-Identifier: AGPL-3.0-or-later
// Blenda - Copyright (C) 2026 the Blenda authors (see AUTHORS).
// Free software under the GNU Affero General Public License v3 or later; see LICENSE.
#include "PresetLibrary.h"

#include "BinaryData.h"

namespace blenda::desktop {

const std::vector<Category>& categories() {
    static const std::vector<Category> c = {
        { "Pianos", "pianos_png" }, { "Electric Pianos", "electric_pianos_png" }, { "Keyboards", "keyboards_png" },
        { "Strings", "strings_png" }, { "Pitched Percussion", "pitched_percussion_png" }, { "Bells", "bells_png" },
        { "Pads Slow", "pads_slow_png" }, { "Pads Bright", "pads_bright_png" }, { "Pads Warm", "pads_warm_png" },
        { "Pads Moving", "pads_moving_png" }, { "Plucks", "plucks_png" }, { "Synth-Bass Sub", "synth_bass_sub_png" },
        { "Synth-Bass Drone", "synth_bass_drone_png" }, { "Synth-Bass", "synth_bass_png" }, { "Classic Leads", "classic_leads_png" },
        { "Hard Leads", "hard_leads_png" }, { "Soft Leads", "soft_leads_png" }, { "Oscillators", "oscillators_png" },
        { "AC Guitars", "ac_guitars_png" }, { "EL Guitars", "el_guitars_png" }, { "Bass Guitars", "bass_guitars_png" },
        { "Choirs", "choirs_png" }, { "Brass", "brass_png" }, { "FX", "fx_png" }, { "Percussion", "percussion_png" },
    };
    return c;
}

juce::String artFor(const juce::String& category) {
    for (const auto& c : categories()) if (category == c.name) return c.art;
    // sample library folders that are not preset categories
    if (category == "Woodwinds") return "soft_leads_png";
    return "oscillators_png";
}

juce::File PresetLibrary::userFolder() {
    return juce::File::getSpecialLocation(juce::File::userDocumentsDirectory).getChildFile("Blenda").getChildFile("Presets");
}

PresetLibrary::PresetLibrary() {
    for (int i = 0; i < BlendaData::namedResourceListSize; ++i) {
        const juce::String file = BlendaData::originalFilenames[i];
        if (!file.endsWithIgnoreCase(".json")) continue;
        int size = 0;
        const char* data = BlendaData::getNamedResource(BlendaData::namedResourceList[i], size);
        PresetEntry e;
        if (data && e.preset.parse(std::string(data, size_t(size)))) entries_.push_back(std::move(e));
    }
    // stable order: category order, then name
    auto catIndex = [](const std::string& c) {
        const auto& cs = categories();
        for (size_t k = 0; k < cs.size(); ++k) if (c == cs[k].name) return int(k);
        return 999;
    };
    std::sort(entries_.begin(), entries_.end(), [&](const PresetEntry& a, const PresetEntry& b) {
        const int ca = catIndex(a.preset.category), cb = catIndex(b.preset.category);
        return ca != cb ? ca < cb : a.preset.name < b.preset.name;
    });
    numFactory_ = int(entries_.size());
    rescanUser();
}

void PresetLibrary::rescanUser() {
    entries_.resize(size_t(numFactory_));
    for (const auto& f : userFolder().findChildFiles(juce::File::findFiles, true, "*.json")) {
        PresetEntry e;
        e.factory = false;
        e.file = f;
        if (e.preset.load(f.getFullPathName().toStdString())) entries_.push_back(std::move(e));
    }
}

juce::Array<int> PresetLibrary::inCategory(const juce::String& category) const {
    juce::Array<int> out;
    for (int i = 0; i < size(); ++i) if (category == juce::String(entries_[size_t(i)].preset.category)) out.add(i);
    return out;
}

juce::Array<int> PresetLibrary::search(const juce::String& text) const {
    juce::Array<int> out;
    const juce::String t = text.trim().toLowerCase();
    for (int i = 0; i < size(); ++i) {
        const auto& p = entries_[size_t(i)].preset;
        juce::String hay = juce::String(p.name) + " " + juce::String(p.category);
        for (const auto& tag : p.tags) hay << " " << juce::String(tag);
        if (t.isEmpty() || hay.toLowerCase().contains(t)) out.add(i);
    }
    return out;
}

int PresetLibrary::find(const juce::String& category, const juce::String& name) const {
    for (int i = 0; i < size(); ++i)
        if (name == juce::String(entries_[size_t(i)].preset.name) && category == juce::String(entries_[size_t(i)].preset.category)) return i;
    return -1;
}

juce::File PresetLibrary::saveUser(const engine::Preset& p) {
    const juce::String cat = p.category.empty() ? "User" : juce::String(p.category);
    auto dir = userFolder().getChildFile(juce::File::createLegalFileName(cat));
    if (!dir.createDirectory()) return {};
    auto f = dir.getChildFile(juce::File::createLegalFileName(juce::String(p.name)) + ".json");
    if (!p.save(f.getFullPathName().toStdString())) return {};
    rescanUser();
    return f;
}

} // namespace blenda::desktop

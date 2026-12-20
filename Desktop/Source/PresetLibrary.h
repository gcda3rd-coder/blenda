// SPDX-License-Identifier: AGPL-3.0-or-later
// Blenda - Copyright (C) 2026 the Blenda authors (see AUTHORS).
// Free software under the GNU Affero General Public License v3 or later; see LICENSE.
//
// The preset browser's data: factory presets (compiled in) and user presets (Documents/Blenda/Presets),
// grouped by Blenda's 25 instrument categories.
#pragma once

#include <juce_core/juce_core.h>

#include "blenda/engine/Preset.h"

namespace blenda::desktop {

struct Category {
    const char* name;
    const char* art;   // instrument illustration resource (Assets/instruments/ui)
};
const std::vector<Category>& categories();
juce::String artFor(const juce::String& category);   // resource name of the category's picture

struct PresetEntry {
    engine::Preset preset;
    bool factory = true;
    juce::File file;   // user presets
};

class PresetLibrary {
public:
    PresetLibrary();
    void rescanUser();
    static juce::File userFolder();

    int size() const noexcept { return int(entries_.size()); }
    const PresetEntry& operator[](int i) const { return entries_[size_t(i)]; }
    juce::Array<int> inCategory(const juce::String& category) const;
    juce::Array<int> search(const juce::String& text) const;
    int find(const juce::String& category, const juce::String& name) const;

    // Saves a user preset (category folder created if needed). Returns the file, or {} on failure.
    juce::File saveUser(const engine::Preset& p);

private:
    std::vector<PresetEntry> entries_;
    int numFactory_ = 0;
};

} // namespace blenda::desktop

// SPDX-License-Identifier: AGPL-3.0-or-later
// Blenda - Copyright (C) 2026 the Blenda authors (see AUTHORS).
// Free software under the GNU Affero General Public License v3 or later; see LICENSE.
//
// Presets: a JSON file with the full sound. Parameters are stored by stable id and plain value; sample sources
// by instrument name (so presets survive library changes); macro routings by parameter id.
//   { "name": "...", "category": "Pianos", "tags": ["warm"], "author": "...",
//     "params": { "l1.engine": 1, "l1.f.cutoff": 1200, ... },     // missing ids take their defaults
//     "sources": { "l1": "Steinway Grand", "l3": "table:Glass" },
//     "macros": [ { "macro": 1, "param": "l1.f.cutoff", "depth": -0.4 }, ... ],
//     "macroNames": ["Tone", "Attack", ...] }
#pragma once

#include "SampleBank.h"
#include "Synth.h"

#include <string>
#include <utility>
#include <vector>

namespace blenda::engine {

struct Preset {
    std::string name, category, author, comment;
    std::vector<std::string> tags;
    std::vector<std::pair<std::string, float>> params;   // id, plain value
    std::string sources[params::kNumLayers];             // "" = none; "table:<name>" = granular table
    struct Macro { int macro = 1; std::string param; float depth = 0.f; };
    std::vector<Macro> macros;
    std::string macroNames[Synth::kMacros];

    bool load(const std::string& path, std::string* error = nullptr);
    bool parse(const std::string& json, std::string* error = nullptr);
    std::string toJson() const;
    bool save(const std::string& path) const;

    // Captures the synth's current sound (all parameters, macro routings; sources from the bank).
    static Preset capture(const Synth& synth, const SampleBank* bank);

    // Applies to a synth: resets every parameter to default, sets the preset's values, resolves sources
    // (loading sample instruments if needed; blocking, so call off the audio thread or while stopped), and
    // sets the macro routings. Unknown ids and missing instruments are reported in `warnings`.
    // loadNow = false: sources are resolved but not loaded (load them later off the audio thread with
    // loadInstrumentsInUse()).
    void apply(Synth& synth, SampleBank* bank, std::vector<std::string>* warnings = nullptr, bool loadNow = true) const;

    // Loads one of this preset's layers into a layer of the synth (that layer's parameters only; the other
    // layers, effects sends, macros and globals are untouched). How the instrument browser works.
    void applyLayer(Synth& synth, SampleBank* bank, int fromLayer, int toLayer,
                    std::vector<std::string>* warnings = nullptr, bool loadNow = true) const;
    int numLayersUsed() const noexcept;   // layers switched on
};

// Loads (blocking) every sample instrument the synth's layers currently use. Returns how many it loaded.
int loadInstrumentsInUse(const Synth& synth, SampleBank& bank);

// Default macro names when a preset does not name them.
const char* defaultMacroName(int macro) noexcept;

} // namespace blenda::engine

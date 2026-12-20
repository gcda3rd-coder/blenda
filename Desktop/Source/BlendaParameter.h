// SPDX-License-Identifier: AGPL-3.0-or-later
// Blenda - Copyright (C) 2026 the Blenda authors (see AUTHORS).
// Free software under the GNU Affero General Public License v3 or later; see LICENSE.
//
// One host parameter per Blenda parameter. The value lives in the synth's lock-free Store (the single source
// of truth); this class translates between the host's 0..1, the parameter's units and display text.
#pragma once

#include <juce_audio_processors/juce_audio_processors.h>

#include "blenda/params/Params.h"

namespace blenda::desktop {

class BlendaParameter final : public juce::RangedAudioParameter {
public:
    BlendaParameter(params::Store& store, int flatIndex);

    int index() const noexcept { return index_; }
    const params::Def& def() const noexcept { return params::defOf(index_); }

    // Message thread: tell the host and the interface about a value changed by Blenda itself (a preset load).
    bool syncFromStore();

    float getValue() const override;
    void setValue(float newValue) override;
    float getDefaultValue() const override;
    juce::String getText(float normalisedValue, int maximumLength) const override;
    float getValueForText(const juce::String& text) const override;
    int getNumSteps() const override;
    bool isDiscrete() const override;
    bool isBoolean() const override;
    juce::String getLabel() const override;
    juce::StringArray getAllValueStrings() const override;
    const juce::NormalisableRange<float>& getNormalisableRange() const override { return range_; }

private:
    params::Store& store_;
    const int index_;
    juce::NormalisableRange<float> range_;
    std::atomic<float> lastNotified_ { 0.f };   // the value the host last knew (set by host writes too)
};

} // namespace blenda::desktop

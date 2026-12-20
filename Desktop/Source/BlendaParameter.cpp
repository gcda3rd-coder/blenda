// SPDX-License-Identifier: AGPL-3.0-or-later
// Blenda - Copyright (C) 2026 the Blenda authors (see AUTHORS).
// Free software under the GNU Affero General Public License v3 or later; see LICENSE.
#include "BlendaParameter.h"

namespace blenda::desktop {

using namespace params;

namespace {
juce::String unitLabel(Unit u) {
    switch (u) {
    case Unit::Db: return "dB";
    case Unit::Hz: return "Hz";
    case Unit::Ms: return "ms";
    case Unit::Sec: return "s";
    case Unit::Pct: return "%";
    case Unit::St: return "st";
    case Unit::Ct: return "ct";
    case Unit::Deg: return "deg";
    case Unit::None: return {};
    }
    return {};
}

juce::String hostName(int index) {
    const int layer = layerOf(index);
    const juce::String n = defOf(index).name;
    return layer < 0 ? n : "L" + juce::String(layer + 1) + " " + n;   // host lists read "L2 Cutoff"
}

juce::String hostId(int index) {
    char id[64];
    fullId(index, id, sizeof id);
    return id;
}
} // namespace

BlendaParameter::BlendaParameter(Store& store, int index)
    : RangedAudioParameter(juce::ParameterID { hostId(index), 1 }, hostName(index),
                           juce::AudioProcessorParameterWithIDAttributes().withLabel(unitLabel(defOf(index).unit))),
      store_(store), index_(index) {
    const Def& d = defOf(index);
    range_ = juce::NormalisableRange<float>(
        d.minValue, d.maxValue,
        [index](float, float, float n) { return fromNorm(defOf(index), n); },
        [index](float, float, float v) { return toNorm(defOf(index), v); },
        [index](float, float, float v) { return clampPlain(defOf(index), v); });
    if (d.discrete()) range_.interval = 1.f;
    lastNotified_.store(getValue());
}

float BlendaParameter::getValue() const { return toNorm(def(), store_.get(index_)); }

void BlendaParameter::setValue(float n) {
    store_.set(index_, fromNorm(def(), juce::jlimit(0.f, 1.f, n)));
    // the host made this change and holds exactly n (unsnapped for steps): remember that, so any later
    // difference - including snapping a step parameter - is reported back
    lastNotified_.store(n, std::memory_order_relaxed);
}

bool BlendaParameter::syncFromStore() {
    const float now = getValue();
    if (std::abs(now - lastNotified_.load(std::memory_order_relaxed)) < 1e-6f) return false;
    lastNotified_.store(now, std::memory_order_relaxed);
    sendValueChangedMessageToListeners(now);
    return true;
}

float BlendaParameter::getDefaultValue() const { return toNorm(def(), def().defaultValue); }

juce::String BlendaParameter::getText(float n, int maximumLength) const {
    char buf[48];
    format(def(), fromNorm(def(), n), buf, sizeof buf);
    juce::String s(buf);
    return maximumLength > 0 ? s.substring(0, maximumLength) : s;
}

float BlendaParameter::getValueForText(const juce::String& text) const {
    float plain = 0.f;
    if (!parse(def(), text.toRawUTF8(), plain)) return getValue();
    return toNorm(def(), plain);
}

int BlendaParameter::getNumSteps() const {
    const Def& d = def();
    if (d.scale == Scale::Bool) return 2;
    if (d.scale == Scale::Choice) return d.numChoices();
    if (d.scale == Scale::Int) return int(d.maxValue - d.minValue) + 1;
    return AudioProcessorParameter::getDefaultNumParameterSteps();
}

bool BlendaParameter::isDiscrete() const { return def().discrete(); }
bool BlendaParameter::isBoolean() const { return def().scale == Scale::Bool; }
juce::String BlendaParameter::getLabel() const { return unitLabel(def().unit); }

juce::StringArray BlendaParameter::getAllValueStrings() const {
    juce::StringArray out;
    const Def& d = def();
    if (d.scale == Scale::Choice)
        for (int c = 0; c < d.numChoices(); ++c) out.add(d.choices[c]);
    else if (d.scale == Scale::Bool) { out.add("Off"); out.add("On"); }
    return out;
}

} // namespace blenda::desktop

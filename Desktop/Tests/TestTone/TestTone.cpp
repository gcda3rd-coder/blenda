// SPDX-License-Identifier: AGPL-3.0-or-later
// A tiny VST3 instrument used only by Blenda's tests: a sine at the played note's pitch, with one parameter
// ("Level") so that saving and restoring the hosted plugin's state can be checked.
#include <juce_audio_processors/juce_audio_processors.h>

class TestTone final : public juce::AudioProcessor {
public:
    TestTone() : AudioProcessor(BusesProperties().withOutput("Out", juce::AudioChannelSet::stereo(), true)) {
        addParameter(level_ = new juce::AudioParameterFloat(juce::ParameterID { "level", 1 }, "Level", 0.f, 1.f, 0.5f));
    }
    const juce::String getName() const override { return "Blenda Test Tone"; }
    void prepareToPlay(double sr, int) override { sr_ = sr; }
    void releaseResources() override {}
    void processBlock(juce::AudioBuffer<float>& b, juce::MidiBuffer& m) override {
        b.clear();
        int pos = 0;
        auto renderTo = [&](int end) {
            for (int i = pos; i < end; ++i) {
                const float v = note_ >= 0 ? level_->get() * float(std::sin(phase_)) : 0.f;
                phase_ += juce::MathConstants<double>::twoPi * juce::MidiMessage::getMidiNoteInHertz(std::max(0, note_)) / sr_;
                for (int c = 0; c < b.getNumChannels(); ++c) b.setSample(c, i, v);
            }
            pos = end;
        };
        for (const auto meta : m) {
            renderTo(std::min(meta.samplePosition, b.getNumSamples()));
            const auto msg = meta.getMessage();
            if (msg.isNoteOn()) note_ = msg.getNoteNumber();
            else if ((msg.isNoteOff() && msg.getNoteNumber() == note_) || msg.isAllNotesOff()) note_ = -1;
        }
        renderTo(b.getNumSamples());
    }
    bool acceptsMidi() const override { return true; }
    bool producesMidi() const override { return false; }
    double getTailLengthSeconds() const override { return 0.0; }
    juce::AudioProcessorEditor* createEditor() override { return new juce::GenericAudioProcessorEditor(*this); }
    bool hasEditor() const override { return true; }
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram(int) override {}
    const juce::String getProgramName(int) override { return {}; }
    void changeProgramName(int, const juce::String&) override {}
    void getStateInformation(juce::MemoryBlock& d) override { juce::MemoryOutputStream(d, false).writeFloat(level_->get()); }
    void setStateInformation(const void* data, int size) override {
        if (size >= 4) *level_ = juce::MemoryInputStream(data, size_t(size), false).readFloat();
    }

private:
    juce::AudioParameterFloat* level_ = nullptr;
    double sr_ = 48000.0, phase_ = 0.0;
    int note_ = -1;
};

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new TestTone(); }

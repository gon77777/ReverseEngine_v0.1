#pragma once

#include <JuceHeader.h>
#include "Engine.h"

// Reverse Engine by AMA51 - segment reverse effect.
// Audio behaviour follows the reproduction spec; naming and UI are original.
class ReverseEngineProcessor : public juce::AudioProcessor
{
public:
    ReverseEngineProcessor();
    ~ReverseEngineProcessor() override = default;

    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override;
    bool isBusesLayoutSupported (const BusesLayout& layouts) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return JucePlugin_Name; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 0.0; }

    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}

    void getStateInformation (juce::MemoryBlock& destData) override;
    void setStateInformation (const void* data, int sizeInBytes) override;

    static juce::AudioProcessorValueTreeState::ParameterLayout createParameterLayout();

    juce::AudioProcessorValueTreeState apvts { *this, nullptr, "Parameters", createParameterLayout() };

private:
    reverseengine::Params readParams (bool& hostIsPlaying);
    void updateLatency (const reverseengine::Params& p);

    reverseengine::Engine engine;
    int lastLatency = -1;

    // Raw parameter pointers, looked up once (no string lookups on the audio thread).
    std::atomic<float>* pSize = nullptr;
    std::atomic<float>* pSizeBeats = nullptr;
    std::atomic<float>* pTriggerLevel = nullptr;
    std::atomic<float>* pTriggerType = nullptr;
    std::atomic<float>* pTriggerMode = nullptr;
    std::atomic<float>* pMaxSize = nullptr;
    std::atomic<float>* pTimeAlign = nullptr;
    std::atomic<float>* pMix = nullptr;
    std::atomic<float>* pStuck = nullptr;

    bool wasPlaying = false;
    std::atomic<bool> resetRequested { false };   // set from non-audio threads

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (ReverseEngineProcessor)
};

#include "PluginProcessor.h"
#include "PluginEditor.h"

ReverseEngineProcessor::ReverseEngineProcessor()
    : AudioProcessor (BusesProperties()
                          .withInput  ("Input",  juce::AudioChannelSet::stereo(), true)
                          .withOutput ("Output", juce::AudioChannelSet::stereo(), true))
{
    pSize         = apvts.getRawParameterValue ("size");
    pSizeBeats    = apvts.getRawParameterValue ("sizeBeats");
    pTriggerLevel = apvts.getRawParameterValue ("triggerLevel");
    pTriggerType  = apvts.getRawParameterValue ("triggerType");
    pTriggerMode  = apvts.getRawParameterValue ("triggerMode");
    pMaxSize      = apvts.getRawParameterValue ("maxSize");
    pTimeAlign    = apvts.getRawParameterValue ("timeAlign");
    pMix          = apvts.getRawParameterValue ("mix");
    pStuck        = apvts.getRawParameterValue ("stuck");
}

juce::AudioProcessorValueTreeState::ParameterLayout ReverseEngineProcessor::createParameterLayout()
{
    using namespace juce;
    std::vector<std::unique_ptr<RangedAudioParameter>> params;

    params.push_back (std::make_unique<AudioParameterFloat> (
        ParameterID { "size", 1 }, "Size",
        NormalisableRange<float> (0.0f, 1.0f, 0.001f), 0.5f));

    params.push_back (std::make_unique<AudioParameterChoice> (
        ParameterID { "sizeBeats", 1 }, "Size Beats",
        StringArray { "1/16 trip", "1/16", "1/16 dot",
                      "1/8 trip",  "1/8",  "1/8 dot",
                      "1/4 trip",  "1/4",  "1/4 dot",
                      "1/2 trip",  "1/2",  "1/2 dot",
                      "1 bar" },
        7));

    params.push_back (std::make_unique<AudioParameterFloat> (
        ParameterID { "triggerLevel", 1 }, "Trigger Level",
        NormalisableRange<float> (-45.0f, 0.0f, 0.1f), -10.0f));

    params.push_back (std::make_unique<AudioParameterChoice> (
        ParameterID { "triggerType", 1 }, "Trigger Type",
        StringArray { "All", "Alternating", "Random" }, 0));

    params.push_back (std::make_unique<AudioParameterChoice> (
        ParameterID { "triggerMode", 1 }, "Trigger Mode",
        StringArray { "Milliseconds", "Note Value", "Trigger on Level" }, 1));

    params.push_back (std::make_unique<AudioParameterChoice> (
        ParameterID { "maxSize", 1 }, "Max Size",
        StringArray { "500 ms", "1 sec", "2 sec" }, 1));

    params.push_back (std::make_unique<AudioParameterBool> (
        ParameterID { "timeAlign", 1 }, "Time Align", true));

    params.push_back (std::make_unique<AudioParameterFloat> (
        ParameterID { "mix", 1 }, "Mix",
        NormalisableRange<float> (0.0f, 100.0f, 0.1f), 100.0f));

    params.push_back (std::make_unique<AudioParameterBool> (
        ParameterID { "stuck", 1 }, "Stuck", false));

    return { params.begin(), params.end() };
}

reverseengine::Params ReverseEngineProcessor::readParams (bool& hostIsPlaying)
{
    reverseengine::Params p;
    p.size           = pSize->load();
    p.sizeBeats      = (int) std::lround (pSizeBeats->load());
    p.triggerLevelDb = pTriggerLevel->load();
    p.triggerType    = (int) std::lround (pTriggerType->load());
    p.triggerMode    = (int) std::lround (pTriggerMode->load());
    p.maxSize        = (int) std::lround (pMaxSize->load());
    p.timeAlign      = pTimeAlign->load() > 0.5f;
    p.mix            = pMix->load();
    p.stuck          = pStuck->load() > 0.5f;

    p.bpm = 120.0;
    hostIsPlaying = false;
    if (auto* playHead = getPlayHead())
    {
        if (auto position = playHead->getPosition())
        {
            if (auto bpm = position->getBpm())
                if (*bpm > 0.0)
                    p.bpm = *bpm;
            hostIsPlaying = position->getIsPlaying();
        }
    }
    return p;
}

void ReverseEngineProcessor::updateLatency (const reverseengine::Params& p)
{
    const int latency = engine.latencySamples (p);
    if (latency != lastLatency)
    {
        lastLatency = latency;
        setLatencySamples (latency);
    }
}

void ReverseEngineProcessor::prepareToPlay (double sampleRate, int)
{
    engine.prepare (sampleRate, 2); // engine is stereo-capable; mono uses ch 0 only
    engine.resetFull();
    wasPlaying = false;
    resetRequested.store (false);
    lastLatency = -1;
    bool playing = false;
    updateLatency (readParams (playing));
}

void ReverseEngineProcessor::releaseResources() {}

bool ReverseEngineProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    const auto in = layouts.getMainInputChannelSet();
    const auto out = layouts.getMainOutputChannelSet();
    if (in != out) return false;
    return in == juce::AudioChannelSet::mono() || in == juce::AudioChannelSet::stereo();
}

void ReverseEngineProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    juce::ScopedNoDenormals noDenormals;

    bool playing = false;
    const auto p = readParams (playing);

    // Spec 2.6: segment state is reset on the rising edge of the host transport.
    // setStateInformation() asks for a reset through a flag instead of touching
    // the engine from another thread.
    if (resetRequested.exchange (false) || (playing && ! wasPlaying))
        engine.resetPartial();
    wasPlaying = playing;

    updateLatency (p);

    const int numCh = std::min (buffer.getNumChannels(), 2);
    float* chans[2] = { nullptr, nullptr };
    for (int ch = 0; ch < numCh; ++ch)
        chans[ch] = buffer.getWritePointer (ch);

    engine.process (chans, numCh, buffer.getNumSamples(), p);
}

void ReverseEngineProcessor::getStateInformation (juce::MemoryBlock& destData)
{
    if (auto xml = apvts.copyState().createXml())
        copyXmlToBinary (*xml, destData);
}

void ReverseEngineProcessor::setStateInformation (const void* data, int sizeInBytes)
{
    if (auto xml = getXmlFromBinary (data, sizeInBytes))
        apvts.replaceState (juce::ValueTree::fromXml (*xml));
    resetRequested.store (true);
}

juce::AudioProcessorEditor* ReverseEngineProcessor::createEditor()
{
    return new ReverseEngineEditor (*this);
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new ReverseEngineProcessor();
}

#pragma once

#include <JuceHeader.h>
#include "PluginProcessor.h"

// Simple flat LookAndFeel shared by all controls.
class ReverseLookAndFeel : public juce::LookAndFeel_V4
{
public:
    ReverseLookAndFeel()
    {
        setColour (juce::Slider::thumbColourId, juce::Colour (0xff4fc3f7));
        setColour (juce::Slider::rotarySliderFillColourId, juce::Colour (0xff4fc3f7));
        setColour (juce::Slider::rotarySliderOutlineColourId, juce::Colour (0xff37474f));
        setColour (juce::ComboBox::backgroundColourId, juce::Colour (0xff263238));
        setColour (juce::ComboBox::textColourId, juce::Colours::white);
        setColour (juce::ComboBox::arrowColourId, juce::Colour (0xff4fc3f7));
        setColour (juce::ToggleButton::textColourId, juce::Colours::white);
        setColour (juce::ToggleButton::tickColourId, juce::Colour (0xff4fc3f7));
        setColour (juce::Label::textColourId, juce::Colour (0xffb0bec5));
        setColour (juce::TooltipWindow::backgroundColourId, juce::Colour (0xee263238));
        setColour (juce::TooltipWindow::textColourId, juce::Colours::white);
    }
};

class ReverseEngineEditor : public juce::AudioProcessorEditor
{
public:
    explicit ReverseEngineEditor (ReverseEngineProcessor&);
    ~ReverseEngineEditor() override;

    void paint (juce::Graphics&) override;
    void resized() override;

private:
    ReverseEngineProcessor& processor;
    ReverseLookAndFeel lookAndFeel;
    juce::TooltipWindow tooltipWindow { this, 400 };

    juce::Label titleLabel, makerLabel;

    juce::Slider sizeSlider, triggerLevelSlider, mixSlider;
    juce::Label sizeLabel, triggerLevelLabel, mixLabel;

    juce::ComboBox sizeBeatsBox, triggerTypeBox, triggerModeBox, maxSizeBox;
    juce::Label sizeBeatsLabel, triggerTypeLabel, triggerModeLabel, maxSizeLabel;

    juce::ToggleButton timeAlignButton { "Time Align" }, stuckButton { "Stuck" };

    using SliderAttachment = juce::AudioProcessorValueTreeState::SliderAttachment;
    using ComboAttachment  = juce::AudioProcessorValueTreeState::ComboBoxAttachment;
    using ButtonAttachment = juce::AudioProcessorValueTreeState::ButtonAttachment;

    std::unique_ptr<SliderAttachment> sizeAtt, triggerLevelAtt, mixAtt;
    std::unique_ptr<ComboAttachment> sizeBeatsAtt, triggerTypeAtt, triggerModeAtt, maxSizeAtt;
    std::unique_ptr<ButtonAttachment> timeAlignAtt, stuckAtt;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (ReverseEngineEditor)
};

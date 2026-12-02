#include "PluginEditor.h"
#include "Engine.h"

namespace
{
void setupRotary (juce::Slider& s, const juce::String& tooltip)
{
    s.setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
    s.setTextBoxStyle (juce::Slider::TextBoxBelow, false, 72, 16);
    s.setTooltip (tooltip);
}

void setupLabel (juce::Label& l, const juce::String& text, juce::Component& owner)
{
    l.setText (text, juce::dontSendNotification);
    l.setJustificationType (juce::Justification::centred);
    l.setFont (juce::Font (13.0f));
    owner.addAndMakeVisible (l);
}

void setupCombo (juce::ComboBox& box, juce::AudioParameterChoice& choice, const juce::String& tooltip)
{
    box.addItemList (choice.choices, 1);
    box.setTooltip (tooltip);
}
} // namespace

ReverseEngineEditor::ReverseEngineEditor (ReverseEngineProcessor& p)
    : AudioProcessorEditor (&p), processor (p)
{
    setLookAndFeel (&lookAndFeel);

    titleLabel.setText ("Reverse Engine", juce::dontSendNotification);
    titleLabel.setFont (juce::Font (24.0f, juce::Font::bold));
    titleLabel.setColour (juce::Label::textColourId, juce::Colours::white);
    addAndMakeVisible (titleLabel);

    makerLabel.setText ("AMA51", juce::dontSendNotification);
    makerLabel.setFont (juce::Font (13.0f));
    addAndMakeVisible (makerLabel);

    auto& apvts = processor.apvts;
    auto choiceParam = [&apvts] (const char* id) {
        return dynamic_cast<juce::AudioParameterChoice*> (apvts.getParameter (id));
    };

    // Sliders (Japanese tooltips)
    setupRotary (sizeSlider, juce::String::fromUTF8 (
        "反転する区間の長さです（Milliseconds / Trigger on Level モード時）。"
        "Max Size で選んだ範囲の中で変化します。Note Value モードでは Size Beats が優先されます。"));
    setupRotary (triggerLevelSlider, juce::String::fromUTF8 (
        "Trigger on Level モードで、入力レベルがこの値（dB）を超えた位置から区間を開始します。"
        "他のモードでは無効です。"));
    setupRotary (mixSlider, juce::String::fromUTF8 (
        "元の音と反転音のミックス比です。等パワー（コサイン／サイン）でクロスフェードします。"));

    triggerLevelSlider.setTextValueSuffix (" dB");
    mixSlider.setTextValueSuffix (" %");

    // Size readout follows the mode: ms display, or the beat name in Note Value mode.
    sizeSlider.textFromValueFunction = [this] (double v) {
        auto& a = processor.apvts;
        const int mode = (int) a.getRawParameterValue ("triggerMode")->load();
        if (mode == 1)
        {
            auto* beats = dynamic_cast<juce::AudioParameterChoice*> (a.getParameter ("sizeBeats"));
            return beats != nullptr ? beats->getCurrentChoiceName() : juce::String();
        }
        const int range = (int) a.getRawParameterValue ("maxSize")->load();
        const double sec = reverseengine::kTimeRanges[range][0]
                         + v * (reverseengine::kTimeRanges[range][1] - reverseengine::kTimeRanges[range][0]);
        return juce::String (sec * 1000.0, 1) + " ms";
    };
    sizeSlider.valueFromTextFunction = [] (const juce::String& text) {
        return text.getDoubleValue() / 1000.0; // not used for editing in practice
    };

    setupLabel (sizeLabel, "Size", *this);
    setupLabel (triggerLevelLabel, "Trigger Level", *this);
    setupLabel (mixLabel, "Mix", *this);
    addAndMakeVisible (sizeSlider);
    addAndMakeVisible (triggerLevelSlider);
    addAndMakeVisible (mixSlider);

    // Combo boxes (Japanese tooltips)
    setupCombo (sizeBeatsBox, *choiceParam ("sizeBeats"), juce::String::fromUTF8 (
        "Note Value モード時の区間の長さ（音価）です。DAW のテンポに同期します。"));
    setupCombo (triggerTypeBox, *choiceParam ("triggerType"), juce::String::fromUTF8 (
        "反転の仕方です。All = すべての区間を反転、Alternating = 1区間おきに反転、"
        "Random = 確率 1/3 で反転します。"));
    setupCombo (triggerModeBox, *choiceParam ("triggerMode"), juce::String::fromUTF8 (
        "区間長の決め方です。Milliseconds = ミリ秒指定、Note Value = 音価（テンポ同期）、"
        "Trigger on Level = 入力レベルを超えた位置から開始します。"));
    setupCombo (maxSizeBox, *choiceParam ("maxSize"), juce::String::fromUTF8 (
        "Size の最大値です（500 ms / 1 sec / 2 sec）。Note Value モードでは無効です。"));

    setupLabel (sizeBeatsLabel, "Size Beats", *this);
    setupLabel (triggerTypeLabel, "Trigger Type", *this);
    setupLabel (triggerModeLabel, "Trigger Mode", *this);
    setupLabel (maxSizeLabel, "Max Size", *this);
    addAndMakeVisible (sizeBeatsBox);
    addAndMakeVisible (triggerTypeBox);
    addAndMakeVisible (triggerModeBox);
    addAndMakeVisible (maxSizeBox);

    // Toggles (Japanese tooltips)
    timeAlignButton.setTooltip (juce::String::fromUTF8 (
        "レイテンシをホストへ報告し、他のトラックとタイミングを揃えます。"
        "オフにすると報告レイテンシは 0 になります。"));
    stuckButton.setTooltip (juce::String::fromUTF8 (
        "現在の区間を保持して、ループ再生し続けます。新しい区間の取り込みは止まります。"));
    addAndMakeVisible (timeAlignButton);
    addAndMakeVisible (stuckButton);

    // Attachments
    sizeAtt         = std::make_unique<SliderAttachment> (apvts, "size", sizeSlider);
    triggerLevelAtt = std::make_unique<SliderAttachment> (apvts, "triggerLevel", triggerLevelSlider);
    mixAtt          = std::make_unique<SliderAttachment> (apvts, "mix", mixSlider);
    sizeBeatsAtt    = std::make_unique<ComboAttachment> (apvts, "sizeBeats", sizeBeatsBox);
    triggerTypeAtt  = std::make_unique<ComboAttachment> (apvts, "triggerType", triggerTypeBox);
    triggerModeAtt  = std::make_unique<ComboAttachment> (apvts, "triggerMode", triggerModeBox);
    maxSizeAtt      = std::make_unique<ComboAttachment> (apvts, "maxSize", maxSizeBox);
    timeAlignAtt    = std::make_unique<ButtonAttachment> (apvts, "timeAlign", timeAlignButton);
    stuckAtt        = std::make_unique<ButtonAttachment> (apvts, "stuck", stuckButton);

    setSize (620, 400);
}

ReverseEngineEditor::~ReverseEngineEditor()
{
    setLookAndFeel (nullptr);
}

void ReverseEngineEditor::paint (juce::Graphics& g)
{
    g.fillAll (juce::Colour (0xff1c262b));
    g.setColour (juce::Colour (0xff263238));
    g.fillRoundedRectangle (getLocalBounds().toFloat().reduced (8.0f), 10.0f);
}

void ReverseEngineEditor::resized()
{
    auto area = getLocalBounds().reduced (24);
    auto header = area.removeFromTop (40);
    titleLabel.setBounds (header.removeFromLeft (300));
    makerLabel.setBounds (header.removeFromRight (80));

    area.removeFromTop (8);
    auto knobs = area.removeFromTop (140);
    const int knobW = knobs.getWidth() / 3;
    auto placeKnob = [] (juce::Rectangle<int> cell, juce::Label& label, juce::Slider& slider) {
        label.setBounds (cell.removeFromTop (18));
        slider.setBounds (cell);
    };
    placeKnob (knobs.removeFromLeft (knobW), sizeLabel, sizeSlider);
    placeKnob (knobs.removeFromLeft (knobW), triggerLevelLabel, triggerLevelSlider);
    placeKnob (knobs, mixLabel, mixSlider);

    area.removeFromTop (10);
    auto combos = area.removeFromTop (110);
    const int comboW = combos.getWidth() / 2;
    auto placeCombo = [] (juce::Rectangle<int> cell, juce::Label& label, juce::ComboBox& box) {
        label.setBounds (cell.removeFromTop (18));
        box.setBounds (cell.removeFromTop (28).reduced (12, 0));
    };
    auto leftCol = combos.removeFromLeft (comboW);
    auto rightCol = combos;
    placeCombo (leftCol.removeFromTop (55), triggerModeLabel, triggerModeBox);
    placeCombo (leftCol, sizeBeatsLabel, sizeBeatsBox);
    placeCombo (rightCol.removeFromTop (55), triggerTypeLabel, triggerTypeBox);
    placeCombo (rightCol, maxSizeLabel, maxSizeBox);

    auto toggles = area.removeFromTop (36);
    timeAlignButton.setBounds (toggles.removeFromLeft (200).reduced (12, 0));
    stuckButton.setBounds (toggles.removeFromLeft (160).reduced (12, 0));
}

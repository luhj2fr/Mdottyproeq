#pragma once
#include "PluginProcessor.h"
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_gui_basics/juce_gui_basics.h>
#include <juce_dsp/juce_dsp.h>

// The curve + live spectrum display, drawn like FabFilter-style graph
class EQDisplay : public juce::Component, private juce::Timer
{
public:
    explicit EQDisplay (MdottyProEQAudioProcessor& p);
    ~EQDisplay() override;

    void paint (juce::Graphics&) override;
    int selectedBand = 0; // 0-based, highlighted band drawn brighter

private:
    void timerCallback() override;
    float freqToX (float freq, float width) const;
    float totalMagnitudeDb (float freq) const;

    MdottyProEQAudioProcessor& processor;
    juce::dsp::FFT fft { 11 }; // 2048-point FFT
    juce::dsp::WindowingFunction<float> window { 2048, juce::dsp::WindowingFunction<float>::hann };
    std::array<float, scopeBufferSize * 2> fftData {};
    std::array<float, scopeBufferSize / 2> magnitudesDb {};
};

class MdottyProEQAudioProcessorEditor : public juce::AudioProcessorEditor
{
public:
    explicit MdottyProEQAudioProcessorEditor (MdottyProEQAudioProcessor&);
    ~MdottyProEQAudioProcessorEditor() override = default;

    void paint (juce::Graphics&) override;
    void resized() override;

private:
    void selectBand (int bandIndexZeroBased);

    MdottyProEQAudioProcessor& processor;

    EQDisplay display;

    std::array<juce::TextButton, numBands> bandButtons;
    int currentBand = 0;

    juce::ToggleButton activeToggle { "Active" };
    juce::ComboBox typeBox;
    juce::Slider freqSlider, gainSlider, qSlider;
    juce::Label freqLabel, gainLabel, qLabel;

    juce::ToggleButton dynamicToggle { "Dynamic EQ" };
    juce::Slider threshSlider, rangeSlider, attackSlider, releaseSlider;
    juce::Label threshLabel, rangeLabel, attackLabel, releaseLabel;

    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> activeAttachment, dynamicAttachment;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ComboBoxAttachment> typeAttachment;
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> freqAttachment, gainAttachment, qAttachment;
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> threshAttachment, rangeAttachment, attackAttachment, releaseAttachment;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (MdottyProEQAudioProcessorEditor)
};

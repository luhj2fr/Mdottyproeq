#include "PluginEditor.h"

//==============================================================================
// EQDisplay: the graph with grid lines, live spectrum, and the EQ curve
//==============================================================================

EQDisplay::EQDisplay (MdottyProEQAudioProcessor& p) : processor (p)
{
    startTimerHz (30);
}

EQDisplay::~EQDisplay() { stopTimer(); }

void EQDisplay::timerCallback() { repaint(); }

float EQDisplay::freqToX (float freq, float width) const
{
    const float logMin = std::log10 (20.0f);
    const float logMax = std::log10 (20000.0f);
    const float logF = std::log10 (juce::jlimit (20.0f, 20000.0f, freq));
    return width * (logF - logMin) / (logMax - logMin);
}

float EQDisplay::totalMagnitudeDb (float freq) const
{
    double sampleRate = processor.getSampleRate();
    if (sampleRate <= 0.0) sampleRate = 44100.0;

    float totalDb = 0.0f;

    for (int b = 1; b <= numBands; ++b)
    {
        const bool active = processor.apvts.getRawParameterValue (MdottyProEQAudioProcessor::paramID (b, "Active"))->load() > 0.5f;
        if (! active) continue;

        const auto type = (BandType) (int) processor.apvts.getRawParameterValue (MdottyProEQAudioProcessor::paramID (b, "Type"))->load();
        const float bandFreq = processor.apvts.getRawParameterValue (MdottyProEQAudioProcessor::paramID (b, "Freq"))->load();
        const float q = processor.apvts.getRawParameterValue (MdottyProEQAudioProcessor::paramID (b, "Q"))->load();
        const float gainDb = processor.apvts.getRawParameterValue (MdottyProEQAudioProcessor::paramID (b, "Gain"))->load();
        const float gainLinear = juce::Decibels::decibelsToGain (gainDb);

        juce::dsp::IIR::Coefficients<float>::Ptr coeffs;
        switch (type)
        {
            case BandType::Bell:      coeffs = juce::dsp::IIR::Coefficients<float>::makePeakFilter (sampleRate, bandFreq, q, gainLinear); break;
            case BandType::LowShelf:  coeffs = juce::dsp::IIR::Coefficients<float>::makeLowShelf (sampleRate, bandFreq, q, gainLinear); break;
            case BandType::HighShelf: coeffs = juce::dsp::IIR::Coefficients<float>::makeHighShelf (sampleRate, bandFreq, q, gainLinear); break;
            case BandType::LowCut:    coeffs = juce::dsp::IIR::Coefficients<float>::makeHighPass (sampleRate, bandFreq, q); break;
            case BandType::HighCut:   coeffs = juce::dsp::IIR::Coefficients<float>::makeLowPass (sampleRate, bandFreq, q); break;
            case BandType::Notch:     coeffs = juce::dsp::IIR::Coefficients<float>::makeNotch (sampleRate, bandFreq, q); break;
        }

        if (coeffs != nullptr)
            totalDb += juce::Decibels::gainToDecibels ((float) coeffs->getMagnitudeForFrequency (freq, sampleRate));
    }

    return totalDb;
}

void EQDisplay::paint (juce::Graphics& g)
{
    auto bounds = getLocalBounds().toFloat();
    const float w = bounds.getWidth();
    const float h = bounds.getHeight();

    g.setColour (juce::Colour (0xff14141c));
    g.fillRoundedRectangle (bounds, 8.0f);

    // Grid: vertical freq lines
    g.setColour (juce::Colour (0xff26262f));
    for (float f : { 50.0f, 100.0f, 500.0f, 1000.0f, 5000.0f, 10000.0f })
    {
        float x = freqToX (f, w);
        g.drawVerticalLine ((int) x, 0.0f, h);
    }
    // Horizontal gain lines (-18, -9, 0, +9, +18 dB across the height)
    for (int db : { -18, -9, 0, 9, 18 })
    {
        float y = h * 0.5f - ((float) db / 24.0f) * (h * 0.5f);
        g.setColour (db == 0 ? juce::Colour (0xff3a3a46) : juce::Colour (0xff22222a));
        g.drawHorizontalLine ((int) y, 0.0f, w);
    }

    // Live spectrum analyzer (behind the curve)
    {
        int writePos = processor.scopeWritePos.load();
        for (int i = 0; i < scopeBufferSize; ++i)
        {
            int idx = (writePos + i) % scopeBufferSize;
            fftData[(size_t) i] = processor.scopeBuffer[(size_t) idx];
        }
        for (int i = scopeBufferSize; i < scopeBufferSize * 2; ++i)
            fftData[(size_t) i] = 0.0f;

        window.multiplyWithWindowingTable (fftData.data(), scopeBufferSize);
        fft.performFrequencyOnlyForwardTransform (fftData.data());

        double sampleRate = processor.getSampleRate();
        if (sampleRate <= 0.0) sampleRate = 44100.0;

        juce::Path spectrumPath;
        spectrumPath.startNewSubPath (0.0f, h);

        for (int i = 1; i < scopeBufferSize / 2; ++i)
        {
            float freq = (float) i * (float) sampleRate / (float) scopeBufferSize;
            if (freq < 20.0f || freq > 20000.0f) continue;

            float magDb = juce::Decibels::gainToDecibels (fftData[(size_t) i] / (float) scopeBufferSize, -80.0f);
            float x = freqToX (freq, w);
            float y = juce::jmap (juce::jlimit (-80.0f, 0.0f, magDb), -80.0f, 0.0f, h, h * 0.15f);
            spectrumPath.lineTo (x, y);
        }
        spectrumPath.lineTo (w, h);
        spectrumPath.closeSubPath();

        g.setColour (juce::Colour (0x335ec4ff));
        g.fillPath (spectrumPath);
    }

    // EQ response curve
    {
        juce::Path curve;
        bool started = false;
        for (float x = 0.0f; x <= w; x += 2.0f)
        {
            float logMin = std::log10 (20.0f);
            float logMax = std::log10 (20000.0f);
            float freq = std::pow (10.0f, logMin + (x / w) * (logMax - logMin));
            float db = juce::jlimit (-24.0f, 24.0f, totalMagnitudeDb (freq));
            float y = h * 0.5f - (db / 24.0f) * (h * 0.5f);

            if (! started) { curve.startNewSubPath (x, y); started = true; }
            else curve.lineTo (x, y);
        }

        g.setColour (juce::Colour (0xff5ec4ff));
        g.strokePath (curve, juce::PathStrokeType (2.5f));
    }
}

//==============================================================================
// Main editor
//==============================================================================

MdottyProEQAudioProcessorEditor::MdottyProEQAudioProcessorEditor (MdottyProEQAudioProcessor& p)
    : AudioProcessorEditor (&p), processor (p), display (p)
{
    addAndMakeVisible (display);

    for (int i = 0; i < numBands; ++i)
    {
        auto& btn = bandButtons[(size_t) i];
        btn.setButtonText ("B" + juce::String (i + 1));
        btn.setClickingTogglesState (false);
        btn.onClick = [this, i] { selectBand (i); };
        addAndMakeVisible (btn);
    }

    auto setupKnob = [this] (juce::Slider& s, juce::Label& l, const juce::String& text)
    {
        s.setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
        s.setTextBoxStyle (juce::Slider::TextBoxBelow, false, 60, 16);
        s.setColour (juce::Slider::rotarySliderFillColourId, juce::Colour (0xff5ec4ff));
        s.setColour (juce::Slider::textBoxTextColourId, juce::Colours::white);
        s.setColour (juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
        addAndMakeVisible (s);

        l.setText (text, juce::dontSendNotification);
        l.setJustificationType (juce::Justification::centred);
        l.setColour (juce::Label::textColourId, juce::Colours::grey);
        l.setFont (juce::Font (11.0f, juce::Font::bold));
        addAndMakeVisible (l);
    };

    setupKnob (freqSlider, freqLabel, "FREQ");
    setupKnob (gainSlider, gainLabel, "GAIN");
    setupKnob (qSlider, qLabel, "Q");
    setupKnob (threshSlider, threshLabel, "THRESH");
    setupKnob (rangeSlider, rangeLabel, "RANGE");
    setupKnob (attackSlider, attackLabel, "ATTACK");
    setupKnob (releaseSlider, releaseLabel, "RELEASE");

    typeBox.addItemList ({ "Bell", "Low Shelf", "High Shelf", "Low Cut", "High Cut", "Notch" }, 1);
    addAndMakeVisible (typeBox);

    activeToggle.setColour (juce::ToggleButton::textColourId, juce::Colours::white);
    dynamicToggle.setColour (juce::ToggleButton::textColourId, juce::Colours::white);
    addAndMakeVisible (activeToggle);
    addAndMakeVisible (dynamicToggle);

    setSize (760, 520);
    selectBand (0);
}

void MdottyProEQAudioProcessorEditor::selectBand (int bandIndexZeroBased)
{
    currentBand = bandIndexZeroBased;
    display.selectedBand = bandIndexZeroBased;
    const int b = bandIndexZeroBased + 1;

    for (int i = 0; i < numBands; ++i)
        bandButtons[(size_t) i].setColour (juce::TextButton::buttonColourId,
            i == bandIndexZeroBased ? juce::Colour (0xff5ec4ff) : juce::Colour (0xff2a2a35));

    auto& apvts = processor.apvts;

    activeAttachment = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (
        apvts, MdottyProEQAudioProcessor::paramID (b, "Active"), activeToggle);
    typeAttachment = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment> (
        apvts, MdottyProEQAudioProcessor::paramID (b, "Type"), typeBox);
    freqAttachment = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (
        apvts, MdottyProEQAudioProcessor::paramID (b, "Freq"), freqSlider);
    gainAttachment = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (
        apvts, MdottyProEQAudioProcessor::paramID (b, "Gain"), gainSlider);
    qAttachment = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (
        apvts, MdottyProEQAudioProcessor::paramID (b, "Q"), qSlider);

    dynamicAttachment = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (
        apvts, MdottyProEQAudioProcessor::paramID (b, "Dynamic"), dynamicToggle);
    threshAttachment = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (
        apvts, MdottyProEQAudioProcessor::paramID (b, "Threshold"), threshSlider);
    rangeAttachment = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (
        apvts, MdottyProEQAudioProcessor::paramID (b, "Range"), rangeSlider);
    attackAttachment = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (
        apvts, MdottyProEQAudioProcessor::paramID (b, "Attack"), attackSlider);
    releaseAttachment = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (
        apvts, MdottyProEQAudioProcessor::paramID (b, "Release"), releaseSlider);
}

void MdottyProEQAudioProcessorEditor::paint (juce::Graphics& g)
{
    juce::ColourGradient bg (juce::Colour (0xff1e1e28), 0, 0, juce::Colour (0xff14141a), 0, (float) getHeight(), false);
    g.setGradientFill (bg);
    g.fillAll();
}

void MdottyProEQAudioProcessorEditor::resized()
{
    auto area = getLocalBounds().reduced (14);

    auto bandRow = area.removeFromTop (30);
    int bw = bandRow.getWidth() / numBands;
    for (int i = 0; i < numBands; ++i)
        bandButtons[(size_t) i].setBounds (bandRow.removeFromLeft (bw).reduced (2));

    area.removeFromTop (8);
    display.setBounds (area.removeFromTop (240));
    area.removeFromTop (12);

    auto toggleRow = area.removeFromTop (26);
    activeToggle.setBounds (toggleRow.removeFromLeft (120));
    dynamicToggle.setBounds (toggleRow.removeFromRight (140));

    area.removeFromTop (8);

    auto knobRow1 = area.removeFromTop (90);
    int kw = knobRow1.getWidth() / 4;
    typeBox.setBounds (knobRow1.removeFromLeft (kw).reduced (10, 30));
    { auto c = knobRow1.removeFromLeft (kw); freqLabel.setBounds (c.removeFromTop (14)); freqSlider.setBounds (c); }
    { auto c = knobRow1.removeFromLeft (kw); gainLabel.setBounds (c.removeFromTop (14)); gainSlider.setBounds (c); }
    { auto c = knobRow1.removeFromLeft (kw); qLabel.setBounds (c.removeFromTop (14)); qSlider.setBounds (c); }

    area.removeFromTop (8);

    auto knobRow2 = area.removeFromTop (90);
    int kw2 = knobRow2.getWidth() / 4;
    { auto c = knobRow2.removeFromLeft (kw2); threshLabel.setBounds (c.removeFromTop (14)); threshSlider.setBounds (c); }
    { auto c = knobRow2.removeFromLeft (kw2); rangeLabel.setBounds (c.removeFromTop (14)); rangeSlider.setBounds (c); }
    { auto c = knobRow2.removeFromLeft (kw2); attackLabel.setBounds (c.removeFromTop (14)); attackSlider.setBounds (c); }
    { auto c = knobRow2.removeFromLeft (kw2); releaseLabel.setBounds (c.removeFromTop (14)); releaseSlider.setBounds (c); }
}

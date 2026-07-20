#include "PluginProcessor.h"
#include "PluginEditor.h"

MdottyProEQAudioProcessor::MdottyProEQAudioProcessor()
    : AudioProcessor (BusesProperties()
                        .withInput  ("Input",  juce::AudioChannelSet::stereo(), true)
                        .withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      apvts (*this, nullptr, "PARAMETERS", createParameterLayout())
{
}

juce::AudioProcessorValueTreeState::ParameterLayout MdottyProEQAudioProcessor::createParameterLayout()
{
    std::vector<std::unique_ptr<juce::RangedAudioParameter>> params;

    juce::StringArray typeChoices { "Bell", "Low Shelf", "High Shelf", "Low Cut", "High Cut", "Notch" };

    for (int b = 1; b <= numBands; ++b)
    {
        // Spread default frequencies across the spectrum so a fresh EQ isn't 6 bands stacked at the same spot
        float defaultFreq = 100.0f * std::pow (2.0f, (float) (b - 1) * 1.7f);
        defaultFreq = juce::jlimit (30.0f, 18000.0f, defaultFreq);

        params.push_back (std::make_unique<juce::AudioParameterBool> (
            juce::ParameterID { paramID (b, "Active"), 1 }, "Band " + juce::String (b) + " Active", b == 1));

        params.push_back (std::make_unique<juce::AudioParameterChoice> (
            juce::ParameterID { paramID (b, "Type"), 1 }, "Band " + juce::String (b) + " Type", typeChoices, 0));

        params.push_back (std::make_unique<juce::AudioParameterFloat> (
            juce::ParameterID { paramID (b, "Freq"), 1 }, "Band " + juce::String (b) + " Freq",
            juce::NormalisableRange<float> (20.0f, 20000.0f, 1.0f, 0.3f), defaultFreq));

        params.push_back (std::make_unique<juce::AudioParameterFloat> (
            juce::ParameterID { paramID (b, "Gain"), 1 }, "Band " + juce::String (b) + " Gain",
            juce::NormalisableRange<float> (-24.0f, 24.0f, 0.1f), 0.0f));

        params.push_back (std::make_unique<juce::AudioParameterFloat> (
            juce::ParameterID { paramID (b, "Q"), 1 }, "Band " + juce::String (b) + " Q",
            juce::NormalisableRange<float> (0.1f, 10.0f, 0.01f, 0.4f), 0.71f));

        params.push_back (std::make_unique<juce::AudioParameterBool> (
            juce::ParameterID { paramID (b, "Dynamic"), 1 }, "Band " + juce::String (b) + " Dynamic", false));

        params.push_back (std::make_unique<juce::AudioParameterFloat> (
            juce::ParameterID { paramID (b, "Threshold"), 1 }, "Band " + juce::String (b) + " Threshold",
            juce::NormalisableRange<float> (-60.0f, 0.0f, 0.1f), -20.0f));

        params.push_back (std::make_unique<juce::AudioParameterFloat> (
            juce::ParameterID { paramID (b, "Range"), 1 }, "Band " + juce::String (b) + " Range",
            juce::NormalisableRange<float> (0.0f, 24.0f, 0.1f), 6.0f));

        params.push_back (std::make_unique<juce::AudioParameterFloat> (
            juce::ParameterID { paramID (b, "Attack"), 1 }, "Band " + juce::String (b) + " Attack",
            juce::NormalisableRange<float> (1.0f, 200.0f, 0.1f, 0.5f), 10.0f));

        params.push_back (std::make_unique<juce::AudioParameterFloat> (
            juce::ParameterID { paramID (b, "Release"), 1 }, "Band " + juce::String (b) + " Release",
            juce::NormalisableRange<float> (20.0f, 1000.0f, 1.0f, 0.4f), 120.0f));
    }

    return { params.begin(), params.end() };
}

void MdottyProEQAudioProcessor::prepareToPlay (double sampleRate, int samplesPerBlock)
{
    currentSampleRate = sampleRate;
    juce::ignoreUnused (samplesPerBlock);

    for (auto& band : bands)
    {
        band.filterL.reset();
        band.filterR.reset();
        band.detectorL.reset();
        band.detectorR.reset();
        band.smoothedReductionDb = 0.0f;
    }
}

bool MdottyProEQAudioProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    return layouts.getMainOutputChannelSet() == juce::AudioChannelSet::stereo()
        && layouts.getMainInputChannelSet()  == juce::AudioChannelSet::stereo();
}

static juce::dsp::IIR::Coefficients<float>::Ptr makeCoeffsForType (BandType type, double sampleRate,
                                                                     float freq, float q, float gainDb)
{
    const float gainLinear = juce::Decibels::decibelsToGain (gainDb);

    switch (type)
    {
        case BandType::Bell:      return juce::dsp::IIR::Coefficients<float>::makePeakFilter (sampleRate, freq, q, gainLinear);
        case BandType::LowShelf:  return juce::dsp::IIR::Coefficients<float>::makeLowShelf (sampleRate, freq, q, gainLinear);
        case BandType::HighShelf: return juce::dsp::IIR::Coefficients<float>::makeHighShelf (sampleRate, freq, q, gainLinear);
        case BandType::LowCut:    return juce::dsp::IIR::Coefficients<float>::makeHighPass (sampleRate, freq, q);
        case BandType::HighCut:   return juce::dsp::IIR::Coefficients<float>::makeLowPass (sampleRate, freq, q);
        case BandType::Notch:     return juce::dsp::IIR::Coefficients<float>::makeNotch (sampleRate, freq, q);
    }
    return juce::dsp::IIR::Coefficients<float>::makePeakFilter (sampleRate, freq, q, 1.0f);
}

void MdottyProEQAudioProcessor::updateBandCoefficients (int bandIndex, double sampleRate, const juce::AudioBuffer<float>& detectionBuffer)
{
    auto& band = bands[(size_t) bandIndex];
    const int b = bandIndex + 1;

    const bool dynamicOn = apvts.getRawParameterValue (paramID (b, "Dynamic"))->load() > 0.5f;
    const auto type = (BandType) (int) apvts.getRawParameterValue (paramID (b, "Type"))->load();
    const float freq = apvts.getRawParameterValue (paramID (b, "Freq"))->load();
    const float q = apvts.getRawParameterValue (paramID (b, "Q"))->load();
    const float staticGain = apvts.getRawParameterValue (paramID (b, "Gain"))->load();

    float dynamicReductionDb = 0.0f;
    const bool gainCapableType = (type == BandType::Bell || type == BandType::LowShelf || type == BandType::HighShelf);

    if (dynamicOn && gainCapableType && detectionBuffer.getNumSamples() > 0)
    {
        // Update the narrow detector filter to match this band's frequency/Q
        auto detCoeffs = juce::dsp::IIR::Coefficients<float>::makeBandPass (sampleRate, freq, juce::jmax (q, 0.5f));
        *band.detectorL.coefficients = *detCoeffs;

        // Measure peak level of this frequency region over the block
        juce::AudioBuffer<float> temp (1, detectionBuffer.getNumSamples());
        temp.copyFrom (0, 0, detectionBuffer, 0, 0, detectionBuffer.getNumSamples());
        auto* d = temp.getWritePointer (0);
        for (int i = 0; i < temp.getNumSamples(); ++i)
            d[i] = band.detectorL.processSample (d[i]);

        const float peak = temp.getMagnitude (0, temp.getNumSamples());
        const float levelDb = juce::Decibels::gainToDecibels (peak, -100.0f);

        const float threshold = apvts.getRawParameterValue (paramID (b, "Threshold"))->load();
        const float range = apvts.getRawParameterValue (paramID (b, "Range"))->load();
        const float attackMs = apvts.getRawParameterValue (paramID (b, "Attack"))->load();
        const float releaseMs = apvts.getRawParameterValue (paramID (b, "Release"))->load();

        const float excess = levelDb - threshold;
        const float targetReduction = juce::jlimit (0.0f, range, excess > 0.0f ? excess : 0.0f);

        const float blockMs = (float) detectionBuffer.getNumSamples() / (float) sampleRate * 1000.0f;
        const float attackCoeff = 1.0f - std::exp (-blockMs / juce::jmax (attackMs, 0.01f));
        const float releaseCoeff = 1.0f - std::exp (-blockMs / juce::jmax (releaseMs, 0.01f));
        const float coeff = targetReduction > band.smoothedReductionDb ? attackCoeff : releaseCoeff;

        band.smoothedReductionDb += (targetReduction - band.smoothedReductionDb) * coeff;
        dynamicReductionDb = band.smoothedReductionDb;
    }
    else
    {
        band.smoothedReductionDb = 0.0f;
    }

    const float effectiveGain = staticGain - dynamicReductionDb;
    auto coeffs = makeCoeffsForType (type, sampleRate, freq, q, effectiveGain);
    *band.filterL.coefficients = *coeffs;
    *band.filterR.coefficients = *coeffs;
}

void MdottyProEQAudioProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    juce::ScopedNoDenormals noDenormals;
    const int numSamples = buffer.getNumSamples();

    // Keep a dry mono copy for dynamic-EQ level detection (detect on the untouched input)
    juce::AudioBuffer<float> dryMono (1, numSamples);
    dryMono.clear();
    for (int ch = 0; ch < buffer.getNumChannels(); ++ch)
        dryMono.addFrom (0, 0, buffer, ch, 0, numSamples, 1.0f / (float) juce::jmax (1, buffer.getNumChannels()));

    for (int b = 0; b < numBands; ++b)
    {
        const bool active = apvts.getRawParameterValue (paramID (b + 1, "Active"))->load() > 0.5f;
        if (! active) continue;

        updateBandCoefficients (b, currentSampleRate, dryMono);

        auto* left  = buffer.getWritePointer (0);
        auto* right = buffer.getNumChannels() > 1 ? buffer.getWritePointer (1) : nullptr;

        for (int i = 0; i < numSamples; ++i)
        {
            left[i] = bands[(size_t) b].filterL.processSample (left[i]);
            if (right != nullptr)
                right[i] = bands[(size_t) b].filterR.processSample (right[i]);
        }
    }

    // Feed the live spectrum analyzer (mono sum of the processed output)
    int writePos = scopeWritePos.load();
    for (int i = 0; i < numSamples; ++i)
    {
        float sample = buffer.getSample (0, i);
        if (buffer.getNumChannels() > 1)
            sample = 0.5f * (sample + buffer.getSample (1, i));

        scopeBuffer[(size_t) writePos] = sample;
        writePos = (writePos + 1) % scopeBufferSize;
    }
    scopeWritePos.store (writePos);
}

void MdottyProEQAudioProcessor::getStateInformation (juce::MemoryBlock& destData)
{
    if (auto state = apvts.copyState(); state.isValid())
        if (auto xml = state.createXml())
            copyXmlToBinary (*xml, destData);
}

void MdottyProEQAudioProcessor::setStateInformation (const void* data, int sizeInBytes)
{
    if (auto xml = getXmlFromBinary (data, sizeInBytes))
        apvts.replaceState (juce::ValueTree::fromXml (*xml));
}

juce::AudioProcessorEditor* MdottyProEQAudioProcessor::createEditor()
{
    return new MdottyProEQAudioProcessorEditor (*this);
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new MdottyProEQAudioProcessor();
}

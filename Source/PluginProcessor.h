#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_dsp/juce_dsp.h>
#include <array>

static constexpr int numBands = 6;
static constexpr int scopeBufferSize = 2048; // for the live spectrum analyzer

enum class BandType { Bell = 0, LowShelf, HighShelf, LowCut, HighCut, Notch };

struct BandDSP
{
    juce::dsp::IIR::Filter<float> filterL, filterR;               // the actual EQ filter applied to audio
    juce::dsp::IIR::Filter<float> detectorL, detectorR;            // narrow bandpass used only to detect level for dynamic EQ
    float smoothedReductionDb = 0.0f;                              // current dynamic gain reduction, smoothed over time
};

class MdottyProEQAudioProcessor : public juce::AudioProcessor
{
public:
    MdottyProEQAudioProcessor();
    ~MdottyProEQAudioProcessor() override = default;

    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return "MdottyProEQ"; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    double getTailLengthSeconds() const override { return 0.0; }

    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}

    void getStateInformation (juce::MemoryBlock& destData) override;
    void setStateInformation (const void* data, int sizeInBytes) override;

    bool isBusesLayoutSupported (const BusesLayout& layouts) const override;

    juce::AudioProcessorValueTreeState apvts;

    // Read-only access for the editor to draw the curve / spectrum
    static juce::String paramID (int band, const juce::String& suffix) { return "band" + juce::String (band) + suffix; }

    // Spectrum analyzer data (mono, continuously overwritten ring buffer)
    std::array<float, scopeBufferSize> scopeBuffer {};
    std::atomic<int> scopeWritePos { 0 };

private:
    juce::AudioProcessorValueTreeState::ParameterLayout createParameterLayout();
    void updateBandCoefficients (int bandIndex, double sampleRate, const juce::AudioBuffer<float>& detectionBuffer);

    std::array<BandDSP, numBands> bands;
    double currentSampleRate = 44100.0;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (MdottyProEQAudioProcessor)
};

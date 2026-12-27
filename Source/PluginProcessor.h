#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_dsp/juce_dsp.h>

#include "DSP/DynamicEQBand.h"
#include "DSP/EnvelopeFollower.h"
#include "DSP/SpectrumAnalyzer.h"

namespace ids
{
#define DC_ID(name) inline constexpr const char* name = #name
DC_ID (bypass);   DC_ID (mode);       DC_ID (bandMode);
DC_ID (lowLo);    DC_ID (lowHi);      DC_ID (midLo);      DC_ID (midHi);    DC_ID (fullLo);  DC_ID (fullHi);
DC_ID (shape);    DC_ID (q);          DC_ID (slope);
DC_ID (threshold); DC_ID (range);     DC_ID (attack);     DC_ID (release);  DC_ID (output);
DC_ID (ratio);    DC_ID (knee);       DC_ID (lookahead);  DC_ID (link);     DC_ID (stereoMode);
DC_ID (scFilter); DC_ID (scLo);       DC_ID (scHi);       DC_ID (scSource); DC_ID (audition);
DC_ID (hold);     DC_ID (dcBlock);    DC_ID (detector);   DC_ID (oversampling);
#undef DC_ID
} // namespace ids

/** Retardo estéreo con crossfade al cambiar la longitud. Sin asignaciones en audio. */
class CrossfadeDelay
{
public:
    void prepare (int maxDelay, double sampleRate)
    {
        buffer.setSize (2, maxDelay + 1, false, true, false);
        step = (float) (1.0 / (0.02 * sampleRate));
        reset (0);
    }

    void reset (int delaySamples) noexcept
    {
        buffer.clear();
        position = 0;
        current = previous = delaySamples;
        fade = 1.0f;
    }

    void setDelay (int delaySamples) noexcept
    {
        if (delaySamples != current && fade >= 1.0f)
        {
            previous = current;
            current = delaySamples;
            fade = 0.0f;
        }
    }

    void process (float& l, float& r) noexcept
    {
        const int size = buffer.getNumSamples();
        auto* left = buffer.getWritePointer (0);
        auto* right = buffer.getWritePointer (1);
        left[position] = l;
        right[position] = r;

        const int a = (position - current + size) % size;
        l = left[a];
        r = right[a];

        if (fade < 1.0f)
        {
            const int b = (position - previous + size) % size;
            l = left[b] + fade * (l - left[b]);
            r = right[b] + fade * (r - right[b]);
            fade = juce::jmin (1.0f, fade + step);
        }

        position = (position + 1) % size;
    }

private:
    juce::AudioBuffer<float> buffer;
    int position = 0, current = 0, previous = 0;
    float fade = 1.0f, step = 0.001f;
};

//==============================================================================
class DynamicChainProcessor : public juce::AudioProcessor,
                              private juce::Timer
{
public:
    DynamicChainProcessor();
    ~DynamicChainProcessor() override;

    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported (const BusesLayout& layouts) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    void processBlockBypassed (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    using juce::AudioProcessor::processBlock;
    using juce::AudioProcessor::processBlockBypassed;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return JucePlugin_Name; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    double getTailLengthSeconds() const override { return 0.0; }

    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}

    void getStateInformation (juce::MemoryBlock&) override;
    void setStateInformation (const void*, int) override;

    juce::AudioProcessorParameter* getBypassParameter() const override;

    /** Recalcula la latencia a partir de LOOKAHEAD y OVERSAMPLING (hilo de mensajes). */
    void refreshLatency();

    static juce::AudioProcessorValueTreeState::ParameterLayout createLayout();

    juce::AudioProcessorValueTreeState apvts;

    // Estado para la interfaz (solo atómicos y FIFOs sin locks).
    dc::SampleFifo mainFifo, sidechainFifo;
    std::atomic<float> gainReductionDb { 0.0f };
    std::atomic<float> inputPeak { 0.0f }, outputPeak { 0.0f };
    std::atomic<bool> sidechainActive { false };
    std::atomic<double> currentSampleRate { 44100.0 };

private:
    static constexpr int chunkSize = 256;
    static constexpr int controlInterval = 16;

    struct Params
    {
        std::atomic<float>* bypass;     std::atomic<float>* mode;      std::atomic<float>* bandMode;
        std::atomic<float>* lowLo;      std::atomic<float>* lowHi;     std::atomic<float>* midLo;
        std::atomic<float>* midHi;      std::atomic<float>* fullLo;    std::atomic<float>* fullHi;
        std::atomic<float>* shape;      std::atomic<float>* q;         std::atomic<float>* slope;
        std::atomic<float>* threshold;  std::atomic<float>* range;     std::atomic<float>* attack;
        std::atomic<float>* release;    std::atomic<float>* output;    std::atomic<float>* ratio;
        std::atomic<float>* knee;       std::atomic<float>* lookahead; std::atomic<float>* link;
        std::atomic<float>* stereoMode; std::atomic<float>* scFilter;  std::atomic<float>* scLo;
        std::atomic<float>* scHi;       std::atomic<float>* scSource;  std::atomic<float>* audition;
        std::atomic<float>* hold;       std::atomic<float>* dcBlock;   std::atomic<float>* detector;
        std::atomic<float>* oversampling;
    };

    void timerCallback() override { refreshLatency(); }
    void process (juce::AudioBuffer<float>&, bool forceBypass);
    void processChunk (float* outL, float* outR, const float* scL, const float* scR,
                       int numSamples, bool forceBypass);
    void updateTargets (bool immediately);
    int computeLatencyConfig() const noexcept;
    int oversamplingLatency (int index) const noexcept;

    Params p {};

    std::array<std::unique_ptr<juce::dsp::Oversampling<float>>, 2> oversamplers;
    std::array<dc::DynamicEQBand, 3> bands;            // 1x, 2x, 4x
    std::array<dc::BandLimiter, 2> keyFilters, auditionFilters;
    std::array<dc::LevelDetector, 2> detectors;
    std::array<dc::EnvelopeFollower, 2> envelopes;
    CrossfadeDelay lookaheadDelay, dryDelay;

    juce::AudioBuffer<float> wet;
    std::array<std::array<float, chunkSize>, 2> input {}, keyBuffer {}, gains {};
    std::array<float, chunkSize> monoMain {}, monoSide {}, loCurve {}, hiCurve {}, qCurve {};

    using Linear = juce::SmoothedValue<float, juce::ValueSmoothingTypes::Linear>;
    using Log    = juce::SmoothedValue<float, juce::ValueSmoothingTypes::Multiplicative>;

    Linear threshold, range, ratio, knee, link, expandMix, bypassMix, dcMix, midGain, sideGain, wetFade;
    Log lo, hi, q, scLo, scHi;

    std::array<float, 2> lastGain {}, dcX1 {}, dcY1 {};
    float dcCoeff = 0.999f;
    int latencyInUse = 0, transitionSamples = 0, presenceSamples = 0;
    int lastSource = -1, lastMode = -1, lastBandMode = -1, lastChannels = -1;
    std::atomic<int> latencyConfig { 0 };              // lookaheadSamples * 4 + índice de oversampling
    bool prepared = false;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (DynamicChainProcessor)
};

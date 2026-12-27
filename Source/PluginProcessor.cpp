#include "PluginProcessor.h"
#include "PluginEditor.h"

namespace
{
constexpr float presenceThreshold = 1.0e-4f;   // -80 dBFS
constexpr float presenceHoldSeconds = 0.05f;

juce::String frequencyText (float hz, int)
{
    return hz >= 1000.0f ? juce::String (hz / 1000.0f, 2) + " kHz" : juce::String (juce::roundToInt (hz)) + " Hz";
}

float frequencyValue (const juce::String& text)
{
    const float v = text.getFloatValue();
    return text.containsIgnoreCase ("k") ? v * 1000.0f : v;
}

juce::NormalisableRange<float> logRange (float minimum, float maximum)
{
    return { minimum, maximum,
             [] (float a, float b, float t) { return a * std::pow (b / a, t); },
             [] (float a, float b, float v) { return std::log (v / a) / std::log (b / a); },
             [] (float a, float b, float v) { return juce::jlimit (a, b, v); } };
}

float attackMs (float amount)  { return 0.1f * std::pow (5000.0f, amount); }   // 0.1 – 500 ms
float releaseMs (float amount) { return 5.0f * std::pow (400.0f, amount); }    // 5 – 2000 ms
} // namespace

juce::AudioProcessorValueTreeState::ParameterLayout DynamicChainProcessor::createLayout()
{
    using Float = juce::AudioParameterFloat;
    using Choice = juce::AudioParameterChoice;
    using Attr = juce::AudioParameterFloatAttributes;
    juce::AudioProcessorValueTreeState::ParameterLayout layout;

    auto choice = [&layout] (const char* id, const char* name, juce::StringArray items, int def, bool automatable = true)
    {
        layout.add (std::make_unique<Choice> (juce::ParameterID { id, 1 }, name, items, def,
                                              juce::AudioParameterChoiceAttributes().withAutomatable (automatable)));
    };

    auto number = [&layout] (const char* id, const char* name, juce::NormalisableRange<float> r, float def, Attr attributes)
    {
        layout.add (std::make_unique<Float> (juce::ParameterID { id, 1 }, name, r, def, attributes));
    };

    auto decibels = Attr().withStringFromValueFunction ([] (float v, int) { return juce::String (v, 1) + " dB"; });
    auto hertz = Attr().withStringFromValueFunction (frequencyText).withValueFromStringFunction (frequencyValue);
    auto percent = Attr().withStringFromValueFunction ([] (float v, int) { return juce::String (juce::roundToInt (v * 100.0f)) + " %"; })
                         .withValueFromStringFunction ([] (const juce::String& s) { return s.getFloatValue() / 100.0f; });

    layout.add (std::make_unique<juce::AudioParameterBool> (juce::ParameterID { ids::bypass, 1 }, "Bypass", false));
    choice (ids::mode, "Mode", { "Compress", "Expand" }, 0);
    choice (ids::bandMode, "Band Mode", { "Low / Sub", "Mid / High", "Full / Custom" }, 0);

    number (ids::lowLo,  "Low: Low Edge",   logRange (40.0f, 200.0f),    40.0f,    hertz);
    number (ids::lowHi,  "Low: High Edge",  logRange (40.0f, 200.0f),    200.0f,   hertz);
    number (ids::midLo,  "Mid: Low Edge",   logRange (300.0f, 12000.0f), 300.0f,   hertz);
    number (ids::midHi,  "Mid: High Edge",  logRange (300.0f, 12000.0f), 12000.0f, hertz);
    number (ids::fullLo, "Full: Low Edge",  logRange (20.0f, 20000.0f),  20.0f,    hertz);
    number (ids::fullHi, "Full: High Edge", logRange (20.0f, 20000.0f),  20000.0f, hertz);

    choice (ids::shape, "Custom Shape", { "Band", "Bell" }, 0);
    number (ids::q, "Custom Bell Q", logRange (0.1f, 18.0f), 1.0f,
            Attr().withStringFromValueFunction ([] (float v, int) { return juce::String (v, 2); }));
    choice (ids::slope, "Slope", { "6 dB/oct", "12 dB/oct", "24 dB/oct", "48 dB/oct" }, 1);

    number (ids::threshold, "Threshold", { -90.0f, 0.0f, 0.1f }, -30.0f, decibels);
    number (ids::range, "Range", { -30.0f, 30.0f, 0.1f }, -12.0f, decibels);

    number (ids::attack, "Attack", { 0.0f, 1.0f }, 0.3f,
            Attr().withStringFromValueFunction ([] (float v, int) { const float ms = attackMs (v); return juce::String (ms, ms < 10.0f ? 2 : 0) + " ms"; })
                  .withValueFromStringFunction ([] (const juce::String& s) { return juce::jlimit (0.0f, 1.0f, std::log (juce::jmax (0.1f, s.getFloatValue()) / 0.1f) / std::log (5000.0f)); }));
    number (ids::release, "Release", { 0.0f, 1.0f }, 0.55f,
            Attr().withStringFromValueFunction ([] (float v, int) { return juce::String (juce::roundToInt (releaseMs (v))) + " ms"; })
                  .withValueFromStringFunction ([] (const juce::String& s) { return juce::jlimit (0.0f, 1.0f, std::log (juce::jmax (5.0f, s.getFloatValue()) / 5.0f) / std::log (400.0f)); }));

    number (ids::output, "Output", { -30.0f, 30.0f, 0.1f }, 0.0f, decibels);

    number (ids::ratio, "Ratio", { 0.0f, 1.0f }, 0.75f,
            Attr().withStringFromValueFunction ([] (float v, int) { return v > 0.995f ? juce::String (juce::CharPointer_UTF8 ("\xe2\x88\x9e:1"))
                                                                                     : juce::String (1.0f / (1.0f - v), 2) + ":1"; })
                  .withValueFromStringFunction ([] (const juce::String& s) { const float r = s.getFloatValue(); return r < 1.0f ? 1.0f : 1.0f - 1.0f / r; }));
    number (ids::knee, "Knee", { 0.0f, 1.0f }, 0.25f,
            Attr().withStringFromValueFunction ([] (float v, int) { return v <= 0.0f ? juce::String ("Hard") : juce::String (v * 24.0f, 1) + " dB"; })
                  .withValueFromStringFunction ([] (const juce::String& s) { return juce::jlimit (0.0f, 1.0f, s.getFloatValue() / 24.0f); }));

    // Cambiar la latencia durante la reproducción no es seguro en un host: no automatizable.
    number (ids::lookahead, "Lookahead", { 0.0f, 20.0f, 0.1f }, 0.0f,
            Attr().withStringFromValueFunction ([] (float v, int) { return juce::String (v, 1) + " ms"; }).withAutomatable (false));

    number (ids::link, "Stereo Link", { 0.0f, 1.0f }, 1.0f, percent);
    choice (ids::stereoMode, "Channel Mode", { "Stereo", "Mid", "Side" }, 0);
    choice (ids::scFilter, "SC Filter", { "Band", "Free" }, 0);
    number (ids::scLo, "SC Low Edge", logRange (20.0f, 20000.0f), 20.0f, hertz);
    number (ids::scHi, "SC High Edge", logRange (20.0f, 20000.0f), 20000.0f, hertz);
    choice (ids::scSource, "SC Source", { "In", "Ext" }, 1);
    choice (ids::audition, "Audition", { "Off", "Key", "Band", "Delta" }, 0);

    number (ids::hold, "Hold", { 0.0f, 500.0f, 0.1f, 0.4f }, 0.0f,
            Attr().withStringFromValueFunction ([] (float v, int) { return juce::String (v, 1) + " ms"; }));
    layout.add (std::make_unique<juce::AudioParameterBool> (juce::ParameterID { ids::dcBlock, 1 }, "DC Blocker", false));
    choice (ids::detector, "Detector", { "Peak", "RMS", "Hybrid" }, 0);
    choice (ids::oversampling, "Oversampling", { "Off", "2x", "4x" }, 0, false);

    return layout;
}

//==============================================================================
DynamicChainProcessor::DynamicChainProcessor()
    : AudioProcessor (BusesProperties()
                          .withInput ("Main", juce::AudioChannelSet::stereo(), true)
                          .withOutput ("Main", juce::AudioChannelSet::stereo(), true)
                          .withInput ("Sidechain", juce::AudioChannelSet::stereo(), true)),
      apvts (*this, nullptr, "DYNAMIC_CHAIN", createLayout())
{
   #define DC_PARAM(name) p.name = apvts.getRawParameterValue (ids::name)
    DC_PARAM (bypass);     DC_PARAM (mode);      DC_PARAM (bandMode);  DC_PARAM (lowLo);
    DC_PARAM (lowHi);      DC_PARAM (midLo);     DC_PARAM (midHi);     DC_PARAM (fullLo);
    DC_PARAM (fullHi);     DC_PARAM (shape);     DC_PARAM (q);         DC_PARAM (slope);
    DC_PARAM (threshold);  DC_PARAM (range);     DC_PARAM (attack);    DC_PARAM (release);
    DC_PARAM (output);     DC_PARAM (ratio);     DC_PARAM (knee);      DC_PARAM (lookahead);
    DC_PARAM (link);       DC_PARAM (stereoMode); DC_PARAM (scFilter); DC_PARAM (scLo);
    DC_PARAM (scHi);       DC_PARAM (scSource);  DC_PARAM (audition);  DC_PARAM (hold);
    DC_PARAM (dcBlock);    DC_PARAM (detector);  DC_PARAM (oversampling);
   #undef DC_PARAM

    startTimerHz (20);
}

DynamicChainProcessor::~DynamicChainProcessor() { stopTimer(); }

bool DynamicChainProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    const auto main = layouts.getMainOutputChannelSet();

    if (main != juce::AudioChannelSet::stereo() && main != juce::AudioChannelSet::mono())
        return false;

    if (layouts.getMainInputChannelSet() != main)
        return false;

    const auto sidechain = layouts.getChannelSet (true, 1);
    return sidechain.isDisabled() || sidechain == juce::AudioChannelSet::mono()
                                  || sidechain == juce::AudioChannelSet::stereo();
}

juce::AudioProcessorParameter* DynamicChainProcessor::getBypassParameter() const
{
    return apvts.getParameter (ids::bypass);
}

int DynamicChainProcessor::oversamplingLatency (int index) const noexcept
{
    if (index <= 0 || oversamplers[(size_t) (index - 1)] == nullptr)
        return 0;

    return juce::roundToInt (oversamplers[(size_t) (index - 1)]->getLatencyInSamples());
}

int DynamicChainProcessor::computeLatencyConfig() const noexcept
{
    const int lookaheadSamples = juce::roundToInt (p.lookahead->load() * 0.001 * currentSampleRate.load());
    return lookaheadSamples * 4 + juce::roundToInt (p.oversampling->load());
}

void DynamicChainProcessor::refreshLatency()
{
    if (! prepared)
        return;

    const int config = computeLatencyConfig();
    latencyConfig.store (config);
    setLatencySamples (config / 4 + oversamplingLatency (config % 4));
}

void DynamicChainProcessor::prepareToPlay (double sampleRate, int)
{
    currentSampleRate.store (sampleRate);

    for (int i = 0; i < 2; ++i)
    {
        oversamplers[(size_t) i] = std::make_unique<juce::dsp::Oversampling<float>> (
            2, (size_t) (i + 1), juce::dsp::Oversampling<float>::filterHalfBandFIREquiripple, true, true);
        oversamplers[(size_t) i]->initProcessing ((size_t) chunkSize);
    }

    for (int i = 0; i < 3; ++i)
        bands[(size_t) i].prepare (sampleRate * (1 << i));

    for (int ch = 0; ch < 2; ++ch)
    {
        keyFilters[(size_t) ch].prepare (sampleRate);
        auditionFilters[(size_t) ch].prepare (sampleRate);
        detectors[(size_t) ch].prepare (sampleRate);
        envelopes[(size_t) ch].reset();
    }

    const int maxLookahead = (int) std::ceil (0.020 * sampleRate) + 1;
    const int maxOsLatency = juce::jmax (oversamplingLatency (1), oversamplingLatency (2));
    lookaheadDelay.prepare (maxLookahead, sampleRate);
    dryDelay.prepare (maxLookahead + maxOsLatency, sampleRate);
    wet.setSize (2, chunkSize, false, true, false);

    for (auto* s : { &threshold, &range, &ratio, &knee, &link, &expandMix, &midGain, &sideGain })
        s->reset (sampleRate, 0.03);

    bypassMix.reset (sampleRate, 0.015);
    dcMix.reset (sampleRate, 0.02);
    wetFade.reset (sampleRate, 0.03);

    for (auto* s : { &lo, &hi, &q, &scLo, &scHi })
        s->reset (sampleRate, 0.03);

    dcCoeff = (float) std::exp (-2.0 * dc::pi * 5.0 / sampleRate);
    dcX1 = dcY1 = lastGain = {};
    transitionSamples = presenceSamples = 0;
    lastSource = lastMode = lastBandMode = lastChannels = -1;

    prepared = true;
    refreshLatency();

    latencyInUse = latencyConfig.load();
    lookaheadDelay.reset (latencyInUse / 4);
    dryDelay.reset (latencyInUse / 4 + oversamplingLatency (latencyInUse % 4));
    wetFade.setCurrentAndTargetValue (1.0f);

    updateTargets (true);
    gainReductionDb.store (0.0f);
    sidechainActive.store (false);
}

void DynamicChainProcessor::updateTargets (bool immediately)
{
    auto set = [immediately] (auto& smoother, float value)
    {
        if (immediately) smoother.setCurrentAndTargetValue (value);
        else             smoother.setTargetValue (value);
    };

    const int bandMode = juce::roundToInt (p.bandMode->load());
    const int channels = juce::roundToInt (p.stereoMode->load());
    const float outputGain = juce::Decibels::decibelsToGain (p.output->load());

    float low  = bandMode == 0 ? p.lowLo->load() : bandMode == 1 ? p.midLo->load() : p.fullLo->load();
    float high = bandMode == 0 ? p.lowHi->load() : bandMode == 1 ? p.midHi->load() : p.fullHi->load();

    if (low > high)
        std::swap (low, high);

    high = juce::jmax (high, low * 1.1f);      // ancho mínimo, aunque los bordes se crucen

    const bool bell = bandMode == 2 && p.shape->load() > 0.5f;
    set (lo, low);
    set (hi, high);
    set (q, p.q->load());

    float keyLow = low, keyHigh = high;

    if (p.scFilter->load() > 0.5f)
    {
        keyLow = juce::jmin (p.scLo->load(), p.scHi->load());
        keyHigh = juce::jmax (p.scLo->load(), p.scHi->load(), keyLow * 1.1f);
    }
    else if (bell)
    {
        const float centre = std::sqrt (low * high);
        const float halfOctaves = std::asinh (0.5f / p.q->load()) / std::log (2.0f);
        keyLow = juce::jmax (10.0f, centre * std::pow (2.0f, -halfOctaves));
        keyHigh = juce::jmin (22000.0f, centre * std::pow (2.0f, halfOctaves));
    }

    set (scLo, keyLow);
    set (scHi, keyHigh);

    set (threshold, p.threshold->load());
    set (range, p.range->load());
    set (ratio, p.ratio->load());
    set (knee, p.knee->load() * 24.0f);
    set (link, p.link->load());
    set (expandMix, p.mode->load());
    set (bypassMix, p.bypass->load() > 0.5f ? 1.0f : 0.0f);
    set (dcMix, p.dcBlock->load() > 0.5f ? 1.0f : 0.0f);
    set (midGain, channels == 2 ? 1.0f : outputGain);
    set (sideGain, channels == 1 ? 1.0f : outputGain);

    const dc::Topology topology { juce::roundToInt (p.slope->load()), bell, static_cast<dc::ChannelMode> (channels) };

    for (auto& band : bands)
        band.setTopology (topology, immediately);

    // Cambios discretos: se suaviza la ganancia unos ms para evitar clics.
    const int source = juce::roundToInt (p.scSource->load());
    const int mode = juce::roundToInt (p.mode->load());

    if (! immediately && (source != lastSource || mode != lastMode || bandMode != lastBandMode || channels != lastChannels))
        transitionSamples = (int) (0.04 * currentSampleRate.load());

    lastSource = source;
    lastMode = mode;
    lastBandMode = bandMode;
    lastChannels = channels;
}

//==============================================================================
void DynamicChainProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    process (buffer, false);
}

void DynamicChainProcessor::processBlockBypassed (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    process (buffer, true);
}

void DynamicChainProcessor::process (juce::AudioBuffer<float>& buffer, bool forceBypass)
{
    const juce::ScopedNoDenormals noDenormals;
    const int numSamples = buffer.getNumSamples();

    auto main = getBusBuffer (buffer, true, 0);
    auto side = getBusBuffer (buffer, true, 1);
    auto out  = getBusBuffer (buffer, false, 0);

    if (! prepared || numSamples == 0 || main.getNumChannels() == 0 || out.getNumChannels() == 0)
        return;

    updateTargets (false);

    const bool stereo = out.getNumChannels() > 1;
    auto* outL = out.getWritePointer (0);
    auto* outR = stereo ? out.getWritePointer (1) : nullptr;
    const float* scL = side.getNumChannels() > 0 ? side.getReadPointer (0) : nullptr;
    const float* scR = side.getNumChannels() > 1 ? side.getReadPointer (1) : scL;

    // Bloques de tamaño fijo: FL Studio puede entregar tamaños variables.
    for (int start = 0; start < numSamples; start += chunkSize)
    {
        const int n = juce::jmin (chunkSize, numSamples - start);
        processChunk (outL + start, outR != nullptr ? outR + start : nullptr,
                      scL != nullptr ? scL + start : nullptr,
                      scR != nullptr ? scR + start : nullptr,
                      n, forceBypass);
    }
}

void DynamicChainProcessor::processChunk (float* outL, float* outR, const float* scL, const float* scR,
                                          int n, bool forceBypass)
{
    const double sampleRate = currentSampleRate.load();

    // --- latencia -----------------------------------------------------------
    const int config = latencyConfig.load();

    if (config != latencyInUse)
    {
        const int oldOs = latencyInUse % 4, newOs = config % 4;
        latencyInUse = config;

        if (oldOs != newOs)
        {
            if (newOs > 0)
                oversamplers[(size_t) (newOs - 1)]->reset();

            bands[(size_t) newOs].reset();
            wetFade.setCurrentAndTargetValue (0.0f);
            wetFade.setTargetValue (1.0f);
        }
    }

    const int lookaheadSamples = latencyInUse / 4;
    const int os = latencyInUse % 4;
    lookaheadDelay.setDelay (lookaheadSamples);
    dryDelay.setDelay (lookaheadSamples + oversamplingLatency (os));

    // --- copia de entradas (la salida comparte memoria con Main) ------------
    float inPeak = 0.0f;

    for (int i = 0; i < n; ++i)
    {
        const float l = outL[i];
        const float r = outR != nullptr ? outR[i] : l;
        input[0][(size_t) i] = l;
        input[1][(size_t) i] = r;
        keyBuffer[0][(size_t) i] = scL != nullptr ? scL[i] : 0.0f;
        keyBuffer[1][(size_t) i] = scR != nullptr ? scR[i] : 0.0f;
        monoMain[(size_t) i] = 0.5f * (l + r);
        monoSide[(size_t) i] = 0.5f * (keyBuffer[0][(size_t) i] + keyBuffer[1][(size_t) i]);
        inPeak = juce::jmax (inPeak, std::abs (l), std::abs (r));
    }

    mainFifo.push (monoMain.data(), n);
    sidechainFifo.push (monoSide.data(), n);

    // --- detector y cálculo de ganancia -------------------------------------
    const bool external = p.scSource->load() > 0.5f;
    const auto detectorMode = static_cast<dc::DetectorMode> (juce::roundToInt (p.detector->load()));
    const auto channelMode = static_cast<dc::ChannelMode> (juce::roundToInt (p.stereoMode->load()));
    const int slope = juce::roundToInt (p.slope->load());
    const float attack = dc::timeCoefficient (attackMs (p.attack->load()), sampleRate);
    const float release = dc::timeCoefficient (releaseMs (p.release->load()), sampleRate);
    const float safeCoeff = dc::timeCoefficient (8.0f, sampleRate);
    const int holdSamples = (int) (p.hold->load() * 0.001f * (float) sampleRate);
    const int presenceHold = (int) (presenceHoldSeconds * sampleRate);
    float maxGain = 0.0f;

    for (int i = 0; i < n; ++i)
    {
        const auto s = (size_t) i;
        const float loNow = lo.getNextValue(), hiNow = hi.getNextValue(), qNow = q.getNextValue();
        const float keyLo = scLo.getNextValue(), keyHi = scHi.getNextValue();
        loCurve[s] = loNow;
        hiCurve[s] = hiNow;
        qCurve[s] = qNow;

        if (i % controlInterval == 0)
        {
            for (int ch = 0; ch < 2; ++ch)
            {
                keyFilters[(size_t) ch].setBand (keyLo, keyHi, slope);
                auditionFilters[(size_t) ch].setBand (loNow, hiNow, slope);
            }
        }

        // Presencia de señal externa, medida en el bus crudo.
        if (std::abs (keyBuffer[0][s]) > presenceThreshold || std::abs (keyBuffer[1][s]) > presenceThreshold)
            presenceSamples = presenceHold;
        else if (presenceSamples > 0)
            --presenceSamples;

        // Regla EXT: la llave sale únicamente del bus Sidechain, nunca de Main.
        float keyL = external ? keyBuffer[0][s] : input[0][s];
        float keyR = external ? keyBuffer[1][s] : input[1][s];

        if (channelMode == dc::ChannelMode::mid)
            keyL = keyR = 0.5f * (keyL + keyR);
        else if (channelMode == dc::ChannelMode::side)
            keyL = keyR = 0.5f * (keyL - keyR);

        keyL = keyFilters[0].process (keyL);
        keyR = keyFilters[1].process (keyR);
        keyBuffer[0][s] = keyL;
        keyBuffer[1][s] = keyR;

        float levelL = detectors[0].process (keyL, detectorMode);
        float levelR = detectors[1].process (keyR, detectorMode);
        const float linked = juce::jmax (levelL, levelR);
        const float linkNow = link.getNextValue();
        levelL += linkNow * (linked - levelL);
        levelR += linkNow * (linked - levelR);

        const float t = threshold.getNextValue(), r = range.getNextValue();
        const float ratioNow = ratio.getNextValue(), kneeNow = knee.getNextValue();
        const float expand = expandMix.getNextValue();
        const bool gated = external && presenceSamples == 0;
        const float limit = std::abs (r);

        float att = attack, rel = release;

        if (transitionSamples > 0)
        {
            --transitionSamples;
            att = juce::jmax (att, safeCoeff);
            rel = juce::jmax (rel, safeCoeff);
        }

        const float levels[2] { levelL, levelR };

        for (int ch = 0; ch < 2; ++ch)
        {
            float target = 0.0f;

            if (! gated)
            {
                const float db = juce::Decibels::gainToDecibels (levels[ch], -120.0f);
                const float down = expand < 1.0f ? dc::computeDynamicAmount (db, t, kneeNow, ratioNow, false) : 0.0f;
                const float up   = expand > 0.0f ? dc::computeDynamicAmount (db, t, kneeNow, ratioNow, true) : 0.0f;
                target = juce::jmin (down + expand * (up - down), limit);
            }

            const float amount = juce::jmin (envelopes[(size_t) ch].process (target, att, rel, gated ? 0 : holdSamples), limit);
            const float gain = r < 0.0f ? -amount : amount;
            gains[(size_t) ch][s] = gain;

            if (std::abs (gain) > std::abs (maxGain))
                maxGain = gain;
        }
    }

    // --- camino de audio: lookahead, EQ (con oversampling opcional) ---------
    auto* wetL = wet.getWritePointer (0);
    auto* wetR = wet.getWritePointer (1);

    for (int i = 0; i < n; ++i)
    {
        wetL[i] = input[0][(size_t) i];
        wetR[i] = input[1][(size_t) i];
        lookaheadDelay.process (wetL[i], wetR[i]);
    }

    auto& band = bands[(size_t) os];

    if (os == 0)
    {
        for (int i = 0; i < n; ++i)
        {
            if (i % controlInterval == 0)
                band.setShape (loCurve[(size_t) i], hiCurve[(size_t) i], qCurve[(size_t) i]);

            band.process (wetL[i], wetR[i], gains[0][(size_t) i], gains[1][(size_t) i]);
        }
    }
    else
    {
        juce::dsp::AudioBlock<float> block (wet.getArrayOfWritePointers(), 2, (size_t) n);
        auto& oversampler = *oversamplers[(size_t) (os - 1)];
        auto up = oversampler.processSamplesUp (block);
        const int factor = 1 << os;
        auto* upL = up.getChannelPointer (0);
        auto* upR = up.getChannelPointer (1);

        for (int i = 0; i < n; ++i)
        {
            if (i % controlInterval == 0)
                band.setShape (loCurve[(size_t) i], hiCurve[(size_t) i], qCurve[(size_t) i]);

            for (int k = 0; k < factor; ++k)
            {
                const float frac = (float) (k + 1) / (float) factor;
                const float gl = lastGain[0] + frac * (gains[0][(size_t) i] - lastGain[0]);
                const float gr = lastGain[1] + frac * (gains[1][(size_t) i] - lastGain[1]);
                band.process (upL[i * factor + k], upR[i * factor + k], gl, gr);
            }

            lastGain = { gains[0][(size_t) i], gains[1][(size_t) i] };
        }

        oversampler.processSamplesDown (block);
    }

    lastGain = { gains[0][(size_t) n - 1], gains[1][(size_t) n - 1] };

    // --- salida: DC blocker, audición, output M/S y bypass ------------------
    const int audition = juce::roundToInt (p.audition->load());

    if (forceBypass)
        bypassMix.setTargetValue (1.0f);

    float peakOut = 0.0f;

    for (int i = 0; i < n; ++i)
    {
        const auto s = (size_t) i;
        float dryL = input[0][s], dryR = input[1][s];
        dryDelay.process (dryL, dryR);

        float samples[2] { wetL[i], wetR[i] };
        const float dry[2] { dryL, dryR };
        const float dcAmount = dcMix.getNextValue();
        const float fadeIn = wetFade.getNextValue();

        for (int ch = 0; ch < 2; ++ch)
        {
            const float blocked = samples[ch] - dcX1[(size_t) ch] + dcCoeff * dcY1[(size_t) ch];
            dcX1[(size_t) ch] = samples[ch];
            dcY1[(size_t) ch] = blocked;
            samples[ch] += dcAmount * (blocked - samples[ch]);
            samples[ch] = dry[ch] + fadeIn * (samples[ch] - dry[ch]);
        }

        const float mg = midGain.getNextValue(), sg = sideGain.getNextValue();
        const float mid = 0.5f * (samples[0] + samples[1]) * mg;
        const float sde = 0.5f * (samples[0] - samples[1]) * sg;
        float l = mid + sde, r = mid - sde;

        // Los filtros de audición corren siempre para no arrancar en frío.
        const float bandL = auditionFilters[0].process (dryL);
        const float bandR = auditionFilters[1].process (dryR);

        if (audition == 1)       { l = keyBuffer[0][s]; r = keyBuffer[1][s]; }
        else if (audition == 2)  { l = bandL; r = bandR; }
        else if (audition == 3)  { l = samples[0] - dry[0]; r = samples[1] - dry[1]; }

        const float bypassed = bypassMix.getNextValue();
        l += bypassed * (dryL - l);
        r += bypassed * (dryR - r);

        if (outR != nullptr)
        {
            outL[i] = l;
            outR[i] = r;
        }
        else
        {
            outL[i] = 0.5f * (l + r);
        }

        peakOut = juce::jmax (peakOut, std::abs (l), std::abs (r));
    }

    // --- medidores -----------------------------------------------------------
    gainReductionDb.store (forceBypass || p.bypass->load() > 0.5f ? 0.0f : maxGain);
    sidechainActive.store (presenceSamples > 0);
    inputPeak.store (juce::jmax (inputPeak.load(), inPeak));
    outputPeak.store (juce::jmax (outputPeak.load(), peakOut));
}

//==============================================================================
void DynamicChainProcessor::getStateInformation (juce::MemoryBlock& destination)
{
    if (auto xml = apvts.copyState().createXml())
        copyXmlToBinary (*xml, destination);
}

void DynamicChainProcessor::setStateInformation (const void* data, int size)
{
    if (auto xml = getXmlFromBinary (data, size))
    {
        if (xml->hasTagName (apvts.state.getType()))
        {
            apvts.replaceState (juce::ValueTree::fromXml (*xml));

            // Un proyecto nunca debe reabrirse en modo de escucha aislada.
            if (auto* audition = apvts.getParameter (ids::audition))
                audition->setValueNotifyingHost (0.0f);
        }
    }
}

juce::AudioProcessorEditor* DynamicChainProcessor::createEditor()
{
    return new DynamicChainEditor (*this);
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new DynamicChainProcessor();
}

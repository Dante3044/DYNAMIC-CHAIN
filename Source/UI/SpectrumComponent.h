#pragma once

#include "LookAndFeel.h"
#include "../PluginProcessor.h"

/** Acceso a los bordes de la banda activa (o del filtro SC libre) con gestos de automatización. */
class BandDragger
{
public:
    enum class Part { none, low, high, body };

    BandDragger (juce::AudioProcessorValueTreeState& state, bool sidechainBand)
        : apvts (state), forSidechain (sidechainBand) {}

    float low() const  { return value (ids_().first); }
    float high() const { return value (ids_().second); }

    void begin (Part newPart)
    {
        part = newPart;

        if (part == Part::none)
            return;

        const auto names = ids_();
        lowParam = apvts.getParameter (names.first);
        highParam = apvts.getParameter (names.second);
        startLow = low();
        startHigh = high();
        lowParam->beginChangeGesture();
        highParam->beginChangeGesture();
    }

    /** ratio = frecuencia actual / frecuencia al pulsar. */
    void drag (double ratio)
    {
        if (part == Part::none)
            return;

        const auto limits = lowParam->getNormalisableRange();

        if (part == Part::low)
            set (lowParam, juce::jlimit (limits.start, startHigh / 1.1f, (float) (startLow * ratio)));
        else if (part == Part::high)
            set (highParam, juce::jlimit (startLow * 1.1f, limits.end, (float) (startHigh * ratio)));
        else
        {
            // Mover el centro conservando el ancho en octavas.
            const float r = juce::jlimit (limits.start / startLow, limits.end / startHigh, (float) ratio);
            set (lowParam, startLow * r);
            set (highParam, startHigh * r);
        }
    }

    void end()
    {
        if (part != Part::none)
        {
            lowParam->endChangeGesture();
            highParam->endChangeGesture();
            part = Part::none;
        }
    }

    /** Ensancha (> 1) o estrecha (< 1) la banda alrededor de su centro geométrico. */
    void scaleWidth (float factor)
    {
        const auto names = ids_();
        auto* l = apvts.getParameter (names.first);
        auto* h = apvts.getParameter (names.second);
        const auto limits = l->getNormalisableRange();
        const float centre = std::sqrt (low() * high());
        const float half = juce::jmax (std::sqrt (1.1f), std::sqrt (high() / low()) * factor);

        for (auto* param : { l, h })
        {
            param->beginChangeGesture();
            set (param, juce::jlimit (limits.start, limits.end, param == l ? centre / half : centre * half));
            param->endChangeGesture();
        }
    }

private:
    std::pair<const char*, const char*> ids_() const
    {
        if (forSidechain)
            return { ids::scLo, ids::scHi };

        const int mode = juce::roundToInt (apvts.getRawParameterValue (ids::bandMode)->load());
        return mode == 0 ? std::make_pair (ids::lowLo, ids::lowHi)
             : mode == 1 ? std::make_pair (ids::midLo, ids::midHi)
                         : std::make_pair (ids::fullLo, ids::fullHi);
    }

    float value (const char* id) const { return apvts.getRawParameterValue (id)->load(); }

    static void set (juce::RangedAudioParameter* param, float v)
    {
        param->setValueNotifyingHost (param->convertTo0to1 (v));
    }

    juce::AudioProcessorValueTreeState& apvts;
    const bool forSidechain;
    Part part = Part::none;
    juce::RangedAudioParameter* lowParam = nullptr;
    juce::RangedAudioParameter* highParam = nullptr;
    float startLow = 0.0f, startHigh = 0.0f;
};

/** Visor: espectro Main y Sidechain, curva de EQ dinámica, medidor de GR y arrastre. */
class SpectrumComponent : public juce::Component,
                          private juce::Timer
{
public:
    explicit SpectrumComponent (DynamicChainProcessor&);
    ~SpectrumComponent() override;

    void paint (juce::Graphics&) override;
    void mouseMove (const juce::MouseEvent&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;

    /** Un ciclo de análisis; lo llama el temporizador a 60 Hz. */
    void tick();

private:
    void timerCallback() override { tick(); }

    juce::Rectangle<float> plot() const;
    float frequencyToX (double frequency) const;
    double xToFrequency (float x) const;
    float gainToY (double db) const;
    std::pair<BandDragger*, BandDragger::Part> hitTestBand (juce::Point<float>);
    float param (const char* id) const;
    juce::Path spectrumPath (const dc::SpectrumAnalyzer&) const;

    DynamicChainProcessor& processor;
    dc::SpectrumAnalyzer mainAnalyzer, sidechainAnalyzer;
    BandDragger band, keyBand;
    BandDragger* dragging = nullptr;
    double dragStartFrequency = 1000.0;
    float displayedGain = 0.0f;
};

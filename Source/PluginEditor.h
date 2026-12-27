#pragma once

#include "PluginProcessor.h"
#include "UI/LookAndFeel.h"
#include "UI/SpectrumComponent.h"

/** Fila de botones excluyentes ligada a un parámetro de tipo lista. */
class Segmented : public juce::Component
{
public:
    Segmented (juce::RangedAudioParameter& parameter, const juce::StringArray& labels);
    void resized() override;

private:
    juce::OwnedArray<juce::TextButton> buttons;
    juce::ParameterAttachment attachment;
};

/** Un botón que recorre las opciones de un parámetro (AUDITION, ST/MID/SIDE). */
class CycleButton : public juce::TextButton
{
public:
    CycleButton (juce::RangedAudioParameter& parameter, juce::StringArray labels);

private:
    juce::StringArray names;
    int index = 0;
    juce::ParameterAttachment attachment;
};

/** Slider + nombre + valor. */
class Control : public juce::Component
{
public:
    Control (juce::AudioProcessorValueTreeState&, const char* id, const juce::String& name, bool rotary);
    void resized() override;
    void paint (juce::Graphics&) override;

    juce::Slider slider;

private:
    juce::String title;
    bool isRotary;
    std::unique_ptr<juce::SliderParameterAttachment> attachment;
};

/** Barra de dos tiradores bajo el selector de modos (bordes y centro de la banda). */
class RangeBar : public juce::Component
{
public:
    explicit RangeBar (juce::AudioProcessorValueTreeState&);
    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;

private:
    std::pair<float, float> thumbs() const;

    juce::AudioProcessorValueTreeState& apvts;
    BandDragger dragger;
    float startX = 0.0f;
};

//==============================================================================
/** Contenido a escala 1:1; el editor lo escala y despliega el panel EXPERT. */
class DynamicChainView : public juce::Component,
                         private juce::Timer
{
public:
    static constexpr int baseWidth = 900, expertWidth = 210, height = 560;

    explicit DynamicChainView (DynamicChainProcessor&);
    ~DynamicChainView() override;

    void paint (juce::Graphics&) override;
    void paintOverChildren (juce::Graphics&) override;
    void resized() override;

    std::function<void()> onLayoutChange;
    bool expertOpen() const;
    float scale() const;

private:
    void timerCallback() override;
    void showSettingsMenu();

    DynamicChainProcessor& processor;
    juce::AudioProcessorValueTreeState& apvts;

    juce::TextButton power, settings, expertTab;
    std::unique_ptr<juce::ParameterAttachment> bypassAttachment;

    SpectrumComponent spectrum;
    Segmented bandMode;
    RangeBar rangeBar;
    Control threshold, range, attack, release, output;
    Segmented mode;
    Control ratio, knee, lookahead;
    Segmented scFilter, scSource;
    CycleButton audition;
    Control link;
    CycleButton channelMode;

    Segmented shape;
    Control q;
    Segmented slope;
    Control hold;
    Segmented detector;
    juce::TextButton dcBlock { "DC BLOCKER" };
    std::unique_ptr<juce::ButtonParameterAttachment> dcAttachment;
    Segmented oversampling;

    float inMeter = 0.0f, outMeter = 0.0f;
    int noSignalFrames = 0;
    bool showNoSignal = false;
};

class DynamicChainEditor : public juce::AudioProcessorEditor
{
public:
    explicit DynamicChainEditor (DynamicChainProcessor&);
    ~DynamicChainEditor() override;

    void resized() override;

private:
    void updateSize();

    DynamicChainLookAndFeel lookAndFeel;
    DynamicChainView view;
};

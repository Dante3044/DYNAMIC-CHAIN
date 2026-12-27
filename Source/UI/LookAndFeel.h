#pragma once

#include <juce_audio_processors/juce_audio_processors.h>

namespace theme
{
const juce::Colour background   { 0xff17171b };
const juce::Colour panel        { 0xff25252b };
const juce::Colour panelDark    { 0xff121216 };
const juce::Colour outline      { 0xff3b3b44 };
const juce::Colour accent       { 0xffb45cff };
const juce::Colour accentBright { 0xffd9a6ff };
const juce::Colour sidechain    { 0xffe0489e };
const juce::Colour text         { 0xffe8e6ee };
const juce::Colour textDim      { 0xff908e9a };
const juce::Colour warning      { 0xffffb347 };

juce::Font font (float height, bool bold = false);
} // namespace theme

class DynamicChainLookAndFeel : public juce::LookAndFeel_V4
{
public:
    DynamicChainLookAndFeel();

    void drawRotarySlider (juce::Graphics&, int x, int y, int width, int height, float position,
                           float startAngle, float endAngle, juce::Slider&) override;
    void drawLinearSlider (juce::Graphics&, int x, int y, int width, int height, float position,
                           float minPosition, float maxPosition, juce::Slider::SliderStyle, juce::Slider&) override;
    void drawButtonBackground (juce::Graphics&, juce::Button&, const juce::Colour&, bool over, bool down) override;
    void drawButtonText (juce::Graphics&, juce::TextButton&, bool over, bool down) override;
};

#include "LookAndFeel.h"

juce::Font theme::font (float height, bool bold)
{
    return juce::Font (juce::FontOptions (height, bold ? juce::Font::bold : juce::Font::plain));
}

DynamicChainLookAndFeel::DynamicChainLookAndFeel()
{
    setColour (juce::PopupMenu::backgroundColourId, theme::panel);
    setColour (juce::PopupMenu::textColourId, theme::text);
    setColour (juce::PopupMenu::highlightedBackgroundColourId, theme::accent.withAlpha (0.45f));
    setColour (juce::TooltipWindow::backgroundColourId, theme::panelDark);
    setColour (juce::TooltipWindow::textColourId, theme::text);
    setColour (juce::Slider::textBoxTextColourId, theme::textDim);
    setColour (juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
    setColour (juce::Label::textWhenEditingColourId, theme::text);
    setColour (juce::TextEditor::backgroundColourId, theme::panelDark);
}

void DynamicChainLookAndFeel::drawRotarySlider (juce::Graphics& g, int x, int y, int width, int height,
                                                float position, float startAngle, float endAngle,
                                                juce::Slider& slider)
{
    const auto area = juce::Rectangle<int> (x, y, width, height).toFloat().reduced (4.0f);
    const float radius = juce::jmin (area.getWidth(), area.getHeight()) * 0.5f;
    const auto centre = area.getCentre();
    const float angle = startAngle + position * (endAngle - startAngle);

    // Los controles bipolares (RANGE, OUTPUT) dibujan el arco desde el cero.
    const bool bipolar = slider.getMinimum() < 0.0 && slider.getMaximum() > 0.0;
    const float zero = bipolar ? (float) slider.valueToProportionOfLength (0.0) : 0.0f;
    const float zeroAngle = startAngle + zero * (endAngle - startAngle);

    juce::Path track, value;
    track.addCentredArc (centre.x, centre.y, radius, radius, 0.0f, startAngle, endAngle, true);
    value.addCentredArc (centre.x, centre.y, radius, radius, 0.0f,
                         juce::jmin (zeroAngle, angle), juce::jmax (zeroAngle, angle), true);

    const juce::PathStrokeType stroke (3.5f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded);
    g.setColour (theme::outline);
    g.strokePath (track, stroke);
    g.setColour (theme::accent.withAlpha (0.25f));
    g.strokePath (value, juce::PathStrokeType (8.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    g.setColour (theme::accent);
    g.strokePath (value, stroke);

    const float body = radius - 8.0f;
    const auto knob = juce::Rectangle<float> (body * 2.0f, body * 2.0f).withCentre (centre);
    g.setGradientFill ({ juce::Colour (0xff5a5a64), centre.x, knob.getY(), juce::Colour (0xff26262c), centre.x, knob.getBottom(), false });
    g.fillEllipse (knob);
    g.setColour (juce::Colours::black.withAlpha (0.6f));
    g.drawEllipse (knob, 1.5f);

    g.setColour (theme::accentBright);
    g.drawLine ({ centre.getPointOnCircumference (body * 0.45f, angle), centre.getPointOnCircumference (body * 0.85f, angle) }, 3.0f);
}

void DynamicChainLookAndFeel::drawLinearSlider (juce::Graphics& g, int x, int y, int width, int height,
                                                float position, float, float,
                                                juce::Slider::SliderStyle, juce::Slider&)
{
    const float cy = (float) y + (float) height * 0.5f;
    const auto track = juce::Rectangle<float> ((float) x, cy - 3.0f, (float) width, 6.0f);
    g.setColour (theme::panelDark);
    g.fillRoundedRectangle (track, 3.0f);
    g.setColour (theme::accent);
    g.fillRoundedRectangle (track.withRight (position), 3.0f);

    const auto thumb = juce::Rectangle<float> (11.0f, 16.0f).withCentre ({ position, cy });
    g.setColour (juce::Colour (0xff6b6b75));
    g.fillRoundedRectangle (thumb, 3.0f);
    g.setColour (theme::accentBright.withAlpha (0.7f));
    g.drawRoundedRectangle (thumb, 3.0f, 1.0f);
}

void DynamicChainLookAndFeel::drawButtonBackground (juce::Graphics& g, juce::Button& button, const juce::Colour&,
                                                    bool over, bool down)
{
    const auto area = button.getLocalBounds().toFloat().reduced (1.0f);
    const bool on = button.getToggleState();

    g.setColour (on ? theme::accent.withAlpha (0.55f) : theme::panel.brighter (over || down ? 0.15f : 0.04f));
    g.fillRoundedRectangle (area, 5.0f);
    g.setColour (on ? theme::accentBright : theme::outline);
    g.drawRoundedRectangle (area, 5.0f, on ? 1.4f : 1.0f);
}

void DynamicChainLookAndFeel::drawButtonText (juce::Graphics& g, juce::TextButton& button, bool, bool)
{
    g.setColour (button.getToggleState() ? juce::Colours::white : theme::textDim.brighter (0.3f));
    g.setFont (theme::font (button.getHeight() > 34 ? 13.0f : 12.0f, true));
    g.drawFittedText (button.getButtonText(), button.getLocalBounds().reduced (3, 1),
                      juce::Justification::centred, 2);
}

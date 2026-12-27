#include "SpectrumComponent.h"

namespace
{
constexpr double minFrequency = 20.0, maxFrequency = 20000.0;
constexpr float gainScale = 33.0f;   // eje de la curva: ±33 dB
}

SpectrumComponent::SpectrumComponent (DynamicChainProcessor& p)
    : processor (p), band (p.apvts, false), keyBand (p.apvts, true)
{
    setOpaque (false);
    startTimerHz (60);
}

SpectrumComponent::~SpectrumComponent()
{
    stopTimer();

    if (dragging != nullptr)
        dragging->end();
}

float SpectrumComponent::param (const char* id) const
{
    return processor.apvts.getRawParameterValue (id)->load();
}

juce::Rectangle<float> SpectrumComponent::plot() const
{
    return getLocalBounds().toFloat().reduced (1.0f).withTrimmedRight (50.0f).withTrimmedBottom (18.0f);
}

float SpectrumComponent::frequencyToX (double f) const
{
    const auto r = plot();
    return r.getX() + r.getWidth() * (float) (std::log (f / minFrequency) / std::log (maxFrequency / minFrequency));
}

double SpectrumComponent::xToFrequency (float x) const
{
    const auto r = plot();
    const double t = (x - r.getX()) / r.getWidth();
    return minFrequency * std::pow (maxFrequency / minFrequency, juce::jlimit (0.0, 1.0, t));
}

float SpectrumComponent::gainToY (double db) const
{
    const auto r = plot();
    return r.getCentreY() - (float) (db / gainScale) * r.getHeight() * 0.5f;
}

void SpectrumComponent::tick()
{
    mainAnalyzer.update (processor.mainFifo);
    sidechainAnalyzer.update (processor.sidechainFifo);
    displayedGain += (processor.gainReductionDb.load() - displayedGain) * 0.4f;
    repaint();
}

juce::Path SpectrumComponent::spectrumPath (const dc::SpectrumAnalyzer& analyzer) const
{
    const auto r = plot();
    const double sampleRate = processor.currentSampleRate.load();
    juce::Path path;
    bool started = false;

    for (float x = r.getX(); x <= r.getRight(); x += 2.0f)
    {
        const double f = xToFrequency (x);
        // Inclinación de 3 dB/oct para que el balance tonal sea legible.
        const float db = analyzer.levelBetween (f, xToFrequency (x + 2.0f), sampleRate)
                       + 3.0f * (float) std::log2 (f / 1000.0);
        const float y = juce::jmap (juce::jlimit (-90.0f, 0.0f, db), -90.0f, 0.0f, r.getBottom(), r.getY());

        if (started)
            path.lineTo (x, y);
        else
            path.startNewSubPath (x, y);

        started = true;
    }

    return path;
}

void SpectrumComponent::paint (juce::Graphics& g)
{
    const auto bounds = getLocalBounds().toFloat();
    const auto r = plot();

    g.setColour (theme::panelDark);
    g.fillRoundedRectangle (bounds, 8.0f);
    g.setColour (theme::outline);
    g.drawRoundedRectangle (bounds.reduced (0.5f), 8.0f, 1.0f);

    g.setFont (theme::font (10.5f));

    for (double f : { 20.0, 50.0, 100.0, 200.0, 500.0, 1000.0, 2000.0, 5000.0, 10000.0, 20000.0 })
    {
        const float x = frequencyToX (f);
        g.setColour (theme::outline.withAlpha (0.45f));
        g.drawVerticalLine (juce::roundToInt (x), r.getY(), r.getBottom());
        const auto label = f >= 1000.0 ? juce::String ((int) (f / 1000.0)) + " kHz" : juce::String ((int) f) + " Hz";
        g.setColour (theme::textDim);
        g.drawText (label, juce::Rectangle<float> (x - 24.0f, r.getBottom() + 2.0f, 48.0f, 13.0f)
                               .constrainedWithin (bounds), juce::Justification::centred);
    }

    for (int db : { 30, 15, 0, -15, -30 })
    {
        const float y = gainToY (db);
        g.setColour (theme::outline.withAlpha (db == 0 ? 0.9f : 0.4f));
        g.drawHorizontalLine (juce::roundToInt (y), r.getX(), r.getRight());
        g.setColour (theme::textDim);
        g.drawText ((db > 0 ? "+" : "") + juce::String (db), juce::Rectangle<float> (r.getRight() + 2.0f, y - 7.0f, 26.0f, 14.0f),
                    juce::Justification::centredRight);
    }

    // Espectros
    {
        juce::Graphics::ScopedSaveState state (g);
        g.reduceClipRegion (r.toNearestInt());

        const auto main = spectrumPath (mainAnalyzer);
        auto fill = main;
        fill.lineTo (r.getRight(), r.getBottom());
        fill.lineTo (r.getX(), r.getBottom());
        fill.closeSubPath();
        g.setGradientFill ({ theme::accent.withAlpha (0.38f), 0.0f, r.getY(), theme::accent.withAlpha (0.03f), 0.0f, r.getBottom(), false });
        g.fillPath (fill);
        g.setColour (theme::accent.withAlpha (0.85f));
        g.strokePath (main, juce::PathStrokeType (1.3f));

        const float dashes[] { 5.0f, 4.0f };
        juce::Path dashed;
        juce::PathStrokeType (1.3f).createDashedStroke (dashed, spectrumPath (sidechainAnalyzer), dashes, 2);
        g.setColour (theme::sidechain);
        g.fillPath (dashed);
    }

    // Banda, curva de rango y curva dinámica
    const int bandMode = juce::roundToInt (param (ids::bandMode));
    const float low = juce::jmin (band.low(), band.high());
    const float high = juce::jmax (band.low(), band.high(), low * 1.1f);
    const dc::Topology topology { juce::roundToInt (param (ids::slope)),
                                  bandMode == 2 && param (ids::shape) > 0.5f,
                                  dc::ChannelMode::stereo };
    const double sampleRate = processor.currentSampleRate.load();
    const double qValue = param (ids::q);

    g.setColour (theme::accent.withAlpha (0.07f));
    g.fillRect (juce::Rectangle<float>::leftTopRightBottom (frequencyToX (low), r.getY(), frequencyToX (high), r.getBottom()));

    auto curve = [&] (double gainDb)
    {
        juce::Path path;
        bool started = false;     // Path::isEmpty() ignora los subtrazos sin líneas

        for (float x = r.getX(); x <= r.getRight(); x += 2.0f)
        {
            const float y = gainToY (dc::bandResponseDb (xToFrequency (x), sampleRate, topology, low, high, qValue, gainDb));

            if (started)
                path.lineTo (x, y);
            else
                path.startNewSubPath (x, y);

            started = true;
        }

        return path;
    };

    {
        const float dashes[] { 3.0f, 4.0f };
        juce::Path dashed;
        juce::PathStrokeType (1.0f).createDashedStroke (dashed, curve (param (ids::range)), dashes, 2);
        g.setColour (theme::textDim.withAlpha (0.8f));
        g.fillPath (dashed);

        const auto live = curve (displayedGain);
        g.setColour (theme::accent.withAlpha (0.3f));
        g.strokePath (live, juce::PathStrokeType (6.0f));
        g.setColour (theme::accentBright);
        g.strokePath (live, juce::PathStrokeType (2.0f));
    }

    auto handle = [&] (float frequency, juce::Colour colour, float y)
    {
        const float x = frequencyToX (frequency);
        g.setColour (colour.withAlpha (0.7f));
        g.drawVerticalLine (juce::roundToInt (x), r.getY(), r.getBottom());
        g.setColour (colour);
        g.fillRoundedRectangle (juce::Rectangle<float> (9.0f, 18.0f).withCentre ({ x, y }), 3.0f);
    };

    handle (low, theme::accentBright, gainToY (0.0));
    handle (high, theme::accentBright, gainToY (0.0));

    if (param (ids::scFilter) > 0.5f)
    {
        handle (keyBand.low(), theme::sidechain, r.getBottom() - 14.0f);
        handle (keyBand.high(), theme::sidechain, r.getBottom() - 14.0f);
    }

    // Lectura de centro, ancho y bordes
    auto hz = [] (double f) { return f >= 1000.0 ? juce::String (f / 1000.0, 2) + " kHz" : juce::String (juce::roundToInt (f)) + " Hz"; };
    g.setColour (theme::text.withAlpha (0.85f));
    g.setFont (theme::font (11.0f));
    g.drawText (hz (low) + " - " + hz (high) + "   |   centro " + hz (std::sqrt (low * high))
                    + "   |   " + juce::String (std::log2 (high / low), 2) + " oct",
                r.reduced (8.0f, 5.0f).removeFromTop (14.0f), juce::Justification::centredLeft);

    g.setColour (theme::accent);
    g.fillRect (r.getRight() - 150.0f, r.getY() + 11.0f, 14.0f, 2.0f);
    g.setColour (theme::sidechain);
    g.fillRect (r.getRight() - 90.0f, r.getY() + 11.0f, 14.0f, 2.0f);
    g.setColour (theme::textDim);
    g.drawText ("MAIN", juce::Rectangle<float> (r.getRight() - 132.0f, r.getY() + 5.0f, 40.0f, 14.0f), juce::Justification::centredLeft);
    g.drawText ("SC", juce::Rectangle<float> (r.getRight() - 72.0f, r.getY() + 5.0f, 40.0f, 14.0f), juce::Justification::centredLeft);

    // Medidor de GR: la barra baja al reducir y sube al realzar.
    auto meter = juce::Rectangle<float> (bounds.getRight() - 19.0f, r.getY() + 6.0f, 10.0f, r.getHeight() - 12.0f);
    g.setColour (theme::panel);
    g.fillRoundedRectangle (meter, 3.0f);
    const float amount = juce::jlimit (-1.0f, 1.0f, displayedGain / 30.0f) * meter.getHeight() * 0.5f;
    g.setColour (displayedGain < 0.0f ? theme::accent : theme::warning);
    g.fillRect (juce::Rectangle<float>::leftTopRightBottom (meter.getX(), meter.getCentreY() - juce::jmax (0.0f, amount),
                                                            meter.getRight(), meter.getCentreY() - juce::jmin (0.0f, amount)));
    g.setColour (theme::textDim);
    g.drawHorizontalLine (juce::roundToInt (meter.getCentreY()), meter.getX() - 2.0f, meter.getRight() + 2.0f);
    g.drawText (juce::String (displayedGain, 1), juce::Rectangle<float> (bounds.getRight() - 34.0f, r.getBottom() + 2.0f, 34.0f, 13.0f),
                juce::Justification::centred);
}

std::pair<BandDragger*, BandDragger::Part> SpectrumComponent::hitTestBand (juce::Point<float> point)
{
    using Part = BandDragger::Part;
    const bool freeKey = param (ids::scFilter) > 0.5f;

    // Los tiradores del filtro SC viven en la franja inferior.
    if (freeKey && point.y > plot().getBottom() - 30.0f)
    {
        if (std::abs (point.x - frequencyToX (keyBand.low())) < 9.0f)  return { &keyBand, Part::low };
        if (std::abs (point.x - frequencyToX (keyBand.high())) < 9.0f) return { &keyBand, Part::high };
    }

    const float x0 = frequencyToX (band.low()), x1 = frequencyToX (band.high());

    if (std::abs (point.x - x1) < 9.0f) return { &band, Part::high };
    if (std::abs (point.x - x0) < 9.0f) return { &band, Part::low };
    if (point.x > x0 && point.x < x1)   return { &band, Part::body };

    return { nullptr, Part::none };
}

void SpectrumComponent::mouseMove (const juce::MouseEvent& e)
{
    const auto part = hitTestBand (e.position).second;
    setMouseCursor (part == BandDragger::Part::body ? juce::MouseCursor::DraggingHandCursor
                  : part == BandDragger::Part::none ? juce::MouseCursor::NormalCursor
                                                    : juce::MouseCursor::LeftRightResizeCursor);
}

void SpectrumComponent::mouseDown (const juce::MouseEvent& e)
{
    const auto [target, part] = hitTestBand (e.position);
    dragging = target;
    dragStartFrequency = xToFrequency (e.position.x);

    if (dragging != nullptr)
        dragging->begin (part);
}

void SpectrumComponent::mouseDrag (const juce::MouseEvent& e)
{
    if (dragging != nullptr)
        dragging->drag (xToFrequency (e.position.x) / dragStartFrequency);
}

void SpectrumComponent::mouseUp (const juce::MouseEvent&)
{
    if (dragging != nullptr)
        dragging->end();

    dragging = nullptr;
}

void SpectrumComponent::mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails& wheel)
{
    if (dragging == nullptr && std::abs (wheel.deltaY) > 0.0f)
        band.scaleWidth (wheel.deltaY > 0.0f ? 1.08f : 1.0f / 1.08f);
}

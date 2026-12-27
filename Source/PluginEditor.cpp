#include "PluginEditor.h"

//==============================================================================
Segmented::Segmented (juce::RangedAudioParameter& parameter, const juce::StringArray& labels)
    : attachment (parameter, [this] (float value)
      {
          if (auto* button = buttons[juce::roundToInt (value)])
              button->setToggleState (true, juce::dontSendNotification);
      })
{
    const int group = 1;

    for (int i = 0; i < labels.size(); ++i)
    {
        auto* button = buttons.add (new juce::TextButton (labels[i]));
        button->setClickingTogglesState (true);
        button->setRadioGroupId (group);
        button->onClick = [this, i]
        {
            if (buttons[i]->getToggleState())
                attachment.setValueAsCompleteGesture ((float) i);
        };
        addAndMakeVisible (button);
    }

    attachment.sendInitialUpdate();
}

void Segmented::resized()
{
    auto area = getLocalBounds();

    for (int i = 0; i < buttons.size(); ++i)
        buttons[i]->setBounds (area.removeFromLeft (area.getWidth() / (buttons.size() - i)));
}

CycleButton::CycleButton (juce::RangedAudioParameter& parameter, juce::StringArray labels)
    : names (std::move (labels)),
      attachment (parameter, [this] (float value)
      {
          index = juce::jlimit (0, names.size() - 1, juce::roundToInt (value));
          setButtonText (names[index]);
          setToggleState (index != 0, juce::dontSendNotification);
      })
{
    onClick = [this] { attachment.setValueAsCompleteGesture ((float) ((index + 1) % names.size())); };
    attachment.sendInitialUpdate();
}

Control::Control (juce::AudioProcessorValueTreeState& state, const char* id, const juce::String& name, bool rotary)
    : title (name), isRotary (rotary)
{
    slider.setSliderStyle (rotary ? juce::Slider::RotaryHorizontalVerticalDrag : juce::Slider::LinearHorizontal);
    slider.setTextBoxStyle (juce::Slider::TextBoxBelow, false, 84, 16);
    addAndMakeVisible (slider);
    attachment = std::make_unique<juce::SliderParameterAttachment> (*state.getParameter (id), slider);
}

void Control::resized()
{
    auto area = getLocalBounds();
    area.removeFromBottom (isRotary ? 0 : 14);
    area.removeFromTop (isRotary ? 16 : 0);
    slider.setBounds (area);
}

void Control::paint (juce::Graphics& g)
{
    g.setColour (theme::text);
    g.setFont (theme::font (11.5f, true));
    auto area = getLocalBounds();
    g.drawText (title, isRotary ? area.removeFromTop (16) : area.removeFromBottom (14), juce::Justification::centred);
}

//==============================================================================
RangeBar::RangeBar (juce::AudioProcessorValueTreeState& state) : apvts (state), dragger (state, false) {}

std::pair<float, float> RangeBar::thumbs() const
{
    const int mode = juce::roundToInt (apvts.getRawParameterValue (ids::bandMode)->load());
    const auto limits = apvts.getParameter (mode == 0 ? ids::lowLo : mode == 1 ? ids::midLo : ids::fullLo)->getNormalisableRange();
    const float width = (float) getWidth() - 12.0f;
    return { 6.0f + width * limits.convertTo0to1 (juce::jlimit (limits.start, limits.end, dragger.low())),
             6.0f + width * limits.convertTo0to1 (juce::jlimit (limits.start, limits.end, dragger.high())) };
}

void RangeBar::paint (juce::Graphics& g)
{
    const auto [x0, x1] = thumbs();
    const float cy = (float) getHeight() * 0.5f;
    g.setColour (theme::panelDark);
    g.fillRoundedRectangle (0.0f, cy - 3.0f, (float) getWidth(), 6.0f, 3.0f);
    g.setColour (theme::accent);
    g.fillRect (juce::Rectangle<float>::leftTopRightBottom (juce::jmin (x0, x1), cy - 3.0f, juce::jmax (x0, x1), cy + 3.0f));
    g.setColour (juce::Colour (0xffaaa8b4));

    for (float x : { x0, x1 })
        g.fillRoundedRectangle (juce::Rectangle<float> (11.0f, 14.0f).withCentre ({ x, cy }), 3.0f);
}

void RangeBar::mouseDown (const juce::MouseEvent& e)
{
    const auto [x0, x1] = thumbs();
    startX = e.position.x;
    dragger.begin (std::abs (startX - x1) < 9.0f ? BandDragger::Part::high
                 : std::abs (startX - x0) < 9.0f ? BandDragger::Part::low
                 : (startX > x0 && startX < x1) ? BandDragger::Part::body
                                                : BandDragger::Part::none);
}

void RangeBar::mouseDrag (const juce::MouseEvent& e)
{
    const int mode = juce::roundToInt (apvts.getRawParameterValue (ids::bandMode)->load());
    const auto limits = apvts.getParameter (mode == 0 ? ids::lowLo : mode == 1 ? ids::midLo : ids::fullLo)->getNormalisableRange();
    const float octaves = std::log2 (limits.end / limits.start);
    dragger.drag (std::pow (2.0f, (e.position.x - startX) / ((float) getWidth() - 12.0f) * octaves));
}

void RangeBar::mouseUp (const juce::MouseEvent&) { dragger.end(); }

//==============================================================================
DynamicChainView::DynamicChainView (DynamicChainProcessor& p)
    : processor (p),
      apvts (p.apvts),
      spectrum (p),
      bandMode (*apvts.getParameter (ids::bandMode), { "LOW / SUB\n40 - 200 Hz", "MID / HIGH\n300 Hz - 12 kHz", "FULL / CUSTOM\nFREE BAND" }),
      rangeBar (apvts),
      threshold (apvts, ids::threshold, "THRESHOLD", true),
      range (apvts, ids::range, "RANGE", true),
      attack (apvts, ids::attack, "ATTACK", true),
      release (apvts, ids::release, "RELEASE", true),
      output (apvts, ids::output, "OUTPUT", true),
      mode (*apvts.getParameter (ids::mode), { "COMPRESS", "EXPAND" }),
      ratio (apvts, ids::ratio, "RATIO", false),
      knee (apvts, ids::knee, "KNEE", false),
      lookahead (apvts, ids::lookahead, "LOOKAHEAD", false),
      scFilter (*apvts.getParameter (ids::scFilter), { "BAND", "FREE" }),
      scSource (*apvts.getParameter (ids::scSource), { "IN", "EXT" }),
      audition (*apvts.getParameter (ids::audition), { "AUDITION", "AUD: KEY", "AUD: BAND", "AUD: DELTA" }),
      link (apvts, ids::link, "STEREO LINK", false),
      channelMode (*apvts.getParameter (ids::stereoMode), { "ST", "MID", "SIDE" }),
      shape (*apvts.getParameter (ids::shape), { "BAND", "BELL" }),
      q (apvts, ids::q, "BELL Q", false),
      slope (*apvts.getParameter (ids::slope), { "6", "12", "24", "48" }),
      hold (apvts, ids::hold, "HOLD", false),
      detector (*apvts.getParameter (ids::detector), { "PEAK", "RMS", "HYB" }),
      oversampling (*apvts.getParameter (ids::oversampling), { "OFF", "2x", "4x" })
{
    for (auto* child : std::initializer_list<juce::Component*> {
             &power, &settings, &expertTab, &spectrum, &bandMode, &rangeBar, &threshold, &range, &attack, &release,
             &output, &mode, &ratio, &knee, &lookahead, &scFilter, &scSource, &audition, &link, &channelMode,
             &shape, &q, &slope, &hold, &detector, &dcBlock, &oversampling })
        addAndMakeVisible (child);

    // Botón de encendido: activo = plugin procesando (bypass apagado).
    power.setButtonText ("ON");
    bypassAttachment = std::make_unique<juce::ParameterAttachment> (*apvts.getParameter (ids::bypass), [this] (float bypassed)
    {
        power.setToggleState (bypassed < 0.5f, juce::dontSendNotification);
        power.setButtonText (bypassed < 0.5f ? "ON" : "OFF");
    });
    power.onClick = [this] { bypassAttachment->setValueAsCompleteGesture (power.getToggleState() ? 1.0f : 0.0f); };
    bypassAttachment->sendInitialUpdate();

    settings.setButtonText (juce::String (juce::CharPointer_UTF8 ("\xe2\x9a\x99")));
    settings.onClick = [this] { showSettingsMenu(); };

    expertTab.setToggleState (expertOpen(), juce::dontSendNotification);
    expertTab.onClick = [this]
    {
        apvts.state.setProperty ("expertOpen", ! expertOpen(), nullptr);
        expertTab.setToggleState (expertOpen(), juce::dontSendNotification);

        if (onLayoutChange != nullptr)
            onLayoutChange();
    };

    dcBlock.setClickingTogglesState (true);
    dcAttachment = std::make_unique<juce::ButtonParameterAttachment> (*apvts.getParameter (ids::dcBlock), dcBlock);

    startTimerHz (30);
}

DynamicChainView::~DynamicChainView() { stopTimer(); }

bool DynamicChainView::expertOpen() const { return (bool) apvts.state.getProperty ("expertOpen", false); }
float DynamicChainView::scale() const { return juce::jlimit (0.75f, 2.0f, (float) apvts.state.getProperty ("uiScale", 1.0f)); }

void DynamicChainView::showSettingsMenu()
{
    juce::PopupMenu menu;
    menu.addSectionHeader ("Tamano de interfaz");
    const std::array<int, 4> sizes { 85, 100, 125, 150 };

    for (int percent : sizes)
        menu.addItem (percent, juce::String (percent) + " %", true, juce::roundToInt (scale() * 100.0f) == percent);

    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (settings),
                        [safe = juce::Component::SafePointer<DynamicChainView> (this)] (int result)
                        {
                            if (safe == nullptr || result == 0)
                                return;

                            safe->apvts.state.setProperty ("uiScale", (float) result / 100.0f, nullptr);

                            if (safe->onLayoutChange != nullptr)
                                safe->onLayoutChange();
                        });
}

void DynamicChainView::resized()
{
    power.setBounds (14, 10, 34, 28);
    settings.setBounds (714, 10, 30, 28);

    spectrum.setBounds (14, 50, 872, 232);
    bandMode.setBounds (200, 288, 500, 40);
    rangeBar.setBounds (200, 330, 500, 18);

    Control* knobs[] { &threshold, &range, &attack, &release, &output };

    for (int i = 0; i < 5; ++i)
        knobs[i]->setBounds (18 + i * 132, 352, 128, 124);

    mode.setBounds (28, 494, 210, 32);
    ratio.setBounds (254, 490, 132, 52);
    knee.setBounds (398, 490, 132, 52);
    lookahead.setBounds (542, 490, 132, 52);

    scFilter.setBounds (702, 358, 152, 30);
    scSource.setBounds (702, 394, 152, 30);
    audition.setBounds (702, 430, 152, 30);
    link.setBounds (692, 490, 122, 52);
    channelMode.setBounds (816, 494, 46, 24);

    expertTab.setBounds (870, 356, 24, 186);

    const int x = baseWidth + 6, w = expertWidth - 24;
    shape.setBounds (x, 76, w, 28);
    q.setBounds (x, 108, w, 52);
    slope.setBounds (x, 190, w, 28);
    hold.setBounds (x, 226, w, 52);
    detector.setBounds (x, 308, w, 28);
    dcBlock.setBounds (x, 352, w, 30);
    oversampling.setBounds (x, 420, w, 28);
}

void DynamicChainView::paint (juce::Graphics& g)
{
    g.fillAll (theme::background);

    g.setColour (theme::text);
    g.setFont (theme::font (19.0f, true));
    g.drawText ("DYNAMIC CHAIN", 58, 10, 170, 28, juce::Justification::centredLeft);

    const juce::Rectangle<int> badge (232, 13, 170, 22);
    g.setColour (theme::panel);
    g.fillRoundedRectangle (badge.toFloat(), 4.0f);
    g.setColour (theme::textDim);
    g.setFont (theme::font (11.0f));
    g.drawText ("SIDECHAIN DYNAMIC EQ", badge, juce::Justification::centred);

    if (showNoSignal)
    {
        g.setColour (theme::warning);
        g.drawText ("No SC Signal", 414, 13, 100, 22, juce::Justification::centredLeft);
    }

    auto meter = [&g] (int y, const char* name, float peak)
    {
        g.setColour (theme::textDim);
        g.setFont (theme::font (10.0f));
        g.drawText (name, 752, y - 3, 26, 11, juce::Justification::centredRight);
        g.setColour (theme::panelDark);
        g.fillRect (784, y, 102, 5);
        const float level = juce::jlimit (0.0f, 1.0f, juce::jmap (juce::Decibels::gainToDecibels (peak, -60.0f), -60.0f, 0.0f, 0.0f, 1.0f));
        g.setColour (peak >= 1.0f ? juce::Colours::red : theme::accent);
        g.fillRect (784.0f, (float) y, 102.0f * level, 5.0f);
    };

    meter (16, "IN", inMeter);
    meter (27, "OUT", outMeter);

    g.setColour (theme::outline);
    g.drawHorizontalLine (350, 14.0f, 196.0f);
    g.drawHorizontalLine (350, 704.0f, 886.0f);
    g.drawVerticalLine (682, 358.0f, 546.0f);

    g.setColour (theme::textDim);
    g.setFont (theme::font (11.5f, true));
    g.drawText ("SIDE CHAIN", 702, 464, 152, 16, juce::Justification::centred);
    g.drawText ("MODE", 28, 528, 210, 14, juce::Justification::centred);

    g.setColour (theme::panel);
    g.fillRect (baseWidth, 0, expertWidth, height);
    g.setColour (theme::textDim);
    const int x = baseWidth + 6, w = expertWidth - 24;
    g.drawText ("EXPERT", x, 16, w, 18, juce::Justification::centred);
    g.drawText ("FORMA (FULL / CUSTOM)", x, 60, w, 14, juce::Justification::centred);
    g.drawText ("PENDIENTE  dB/oct", x, 174, w, 14, juce::Justification::centred);
    g.drawText ("DETECTOR", x, 292, w, 14, juce::Justification::centred);
    g.drawText ("OVERSAMPLING", x, 404, w, 14, juce::Justification::centred);
    g.setFont (theme::font (11.0f));
    g.drawText ("Latencia: " + juce::String (processor.getLatencySamples()) + " muestras", x, 460, w, 16,
                juce::Justification::centred);
}

void DynamicChainView::paintOverChildren (juce::Graphics& g)
{
    // Rótulo vertical de la pestaña EXPERT.
    const auto area = expertTab.getBounds().toFloat();
    juce::Graphics::ScopedSaveState state (g);
    g.addTransform (juce::AffineTransform::rotation (-juce::MathConstants<float>::halfPi, area.getCentreX(), area.getCentreY()));
    g.setColour (expertTab.getToggleState() ? juce::Colours::white : theme::textDim);
    g.setFont (theme::font (11.5f, true));
    g.drawText ("EXPERT", juce::Rectangle<float> (area.getHeight(), area.getWidth()).withCentre (area.getCentre()),
                juce::Justification::centred);
}

void DynamicChainView::timerCallback()
{
    inMeter = juce::jmax (processor.inputPeak.exchange (0.0f), inMeter * 0.85f);
    outMeter = juce::jmax (processor.outputPeak.exchange (0.0f), outMeter * 0.85f);

    // Medio segundo sin señal antes de avisar, para que no parpadee.
    const bool external = apvts.getRawParameterValue (ids::scSource)->load() > 0.5f;
    noSignalFrames = (external && ! processor.sidechainActive.load()) ? noSignalFrames + 1 : 0;
    showNoSignal = noSignalFrames > 15;

    const bool custom = juce::roundToInt (apvts.getRawParameterValue (ids::bandMode)->load()) == 2;
    shape.setEnabled (custom);
    q.setEnabled (custom && apvts.getRawParameterValue (ids::shape)->load() > 0.5f);

    rangeBar.repaint();
    repaint (0, 0, baseWidth, 48);

    if (expertOpen())
        repaint (baseWidth, 450, expertWidth, 40);
}

//==============================================================================
DynamicChainEditor::DynamicChainEditor (DynamicChainProcessor& p)
    : AudioProcessorEditor (p), view (p)
{
    setLookAndFeel (&lookAndFeel);
    addAndMakeVisible (view);
    sendLookAndFeelChange();     // aplica los colores a las cajas de texto ya creadas
    view.onLayoutChange = [this] { updateSize(); };
    updateSize();
}

DynamicChainEditor::~DynamicChainEditor()
{
    setLookAndFeel (nullptr);
}

void DynamicChainEditor::updateSize()
{
    const int width = DynamicChainView::baseWidth + (view.expertOpen() ? DynamicChainView::expertWidth : 0);
    const float s = view.scale();
    view.setTransform (juce::AffineTransform::scale (s));
    setSize (juce::roundToInt ((float) width * s), juce::roundToInt ((float) DynamicChainView::height * s));
    resized();
}

void DynamicChainEditor::resized()
{
    view.setBounds (0, 0, DynamicChainView::baseWidth + DynamicChainView::expertWidth, DynamicChainView::height);
}

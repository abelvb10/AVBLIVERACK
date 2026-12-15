#include "ChannelStrip.h"

namespace
{
    constexpr float minDb = -60.0f;
    constexpr float maxDb = 12.0f;

    float gainToDb (float gain)
    {
        return gain <= 0.0001f ? minDb : juce::jlimit (minDb, maxDb, juce::Decibels::gainToDecibels (gain));
    }

    float dbToGain (float db)
    {
        return db <= minDb + 0.05f ? 0.0f : juce::Decibels::decibelsToGain (db);
    }

    float levelToMeter (float peak)
    {
        const float db = juce::Decibels::gainToDecibels (peak, -80.0f);
        return juce::jlimit (0.0f, 1.0f, juce::jmap (db, -60.0f, 6.0f, 0.0f, 1.0f));
    }
}

//==============================================================================
void MeterBar::setLevels (float peak0, float peak1, int channels)
{
    numChannels = channels;
    level[0] = levelToMeter (peak0);
    level[1] = levelToMeter (peak1);

    bool changed = false;

    for (int i = 0; i < 2; ++i)
    {
        const float next = juce::jmax (level[i], shownLevel[i] * 0.86f);

        if (std::abs (next - shownLevel[i]) > 0.002f)
            changed = true;

        shownLevel[i] = next;
    }

    if (changed)
        repaint();
}

void MeterBar::paint (juce::Graphics& g)
{
    auto area = getLocalBounds().toFloat().reduced (0.5f);
    g.setColour (juce::Colour (0xff080d12));
    g.fillRoundedRectangle (area, 2.0f);

    // Escala lateral en dB y barras LED verdes segmentadas.
    auto barArea = area.withWidth (area.getWidth() * 0.58f);
    auto scaleArea = area.withLeft (barArea.getRight() + 2.0f);
    g.setColour (juce::Colour (0xff53616b).withAlpha (0.55f));
    for (float db : { -60.0f, -30.0f, -18.0f, -12.0f, -6.0f, 0.0f })
    {
        const float norm = juce::jmap (db, -60.0f, 6.0f, 0.0f, 1.0f);
        const float y = area.getBottom() - 2.0f - norm * (area.getHeight() - 4.0f);
        g.drawHorizontalLine (juce::roundToInt (y), barArea.getX() + 1.0f, barArea.getRight() - 1.0f);
        g.setColour (juce::Colour (0xff8c9aa5));
        g.setFont (juce::FontOptions (7.5f));
        g.drawText (juce::String ((int) db), scaleArea.getX(), juce::roundToInt (y) - 5,
                    scaleArea.getWidth(), 10, juce::Justification::centredLeft);
        g.setColour (juce::Colour (0xff53616b).withAlpha (0.55f));
    }

    const float gap = 1.5f;
    const float barW = (barArea.getWidth() - gap * (float) (numChannels + 1)) / (float) numChannels;
    const int segments = juce::jmax (8, (int) (area.getHeight() / 5.0f));
    const float segmentGap = 2.0f;
    const float segmentHeight = juce::jmax (1.0f, (area.getHeight() - (segments - 1) * segmentGap) / segments);

    for (int c = 0; c < numChannels; ++c)
    {
        const float x = barArea.getX() + gap + (float) c * (barW + gap);
        const int litSegments = juce::roundToInt (shownLevel[c] * segments);
        for (int seg = 0; seg < litSegments; ++seg)
        {
            const float y = area.getBottom() - 2.0f - (float) (seg + 1) * (segmentHeight + segmentGap) + segmentGap;
            g.setColour (seg > segments * 0.88f ? juce::Colour (0xffe4ad36)
                         : seg > segments * 0.72f ? juce::Colour (0xff9edb38)
                                                  : juce::Colour (0xff21d45a));
            g.fillRect (juce::Rectangle<float> (x, y, barW, segmentHeight));
        }
    }

    g.setColour (juce::Colour (0xff43515d));
    g.drawRoundedRectangle (area, 2.0f, 1.0f);
}

//==============================================================================
void SlotComponent::setContent (const juce::String& pluginName, bool isOccupied, bool isBypassed)
{
    if (name == pluginName && occupied == isOccupied && bypassed == isBypassed)
        return;

    name = pluginName;
    occupied = isOccupied;
    bypassed = isBypassed;
    repaint();
}

void SlotComponent::paint (juce::Graphics& g)
{
    auto r = getLocalBounds().toFloat().reduced (1.0f);

    if (! occupied)
    {
        g.setColour (hl::colours::stripAlt);
        g.fillRect (r);
        g.setColour (hl::colours::outline.withAlpha (0.7f));
        g.drawRect (r, 1.0f);
        return;
    }

    g.setColour (bypassed ? hl::colours::slotBypass : hl::colours::slot);
    g.fillRect (r);

    // LED de bypass
    auto led = juce::Rectangle<float> (r.getX() + 3.0f, r.getCentreY() - 3.0f, 6.0f, 6.0f);
    g.setColour (bypassed ? juce::Colour (0xff0e141a) : juce::Colour (0xffbfffd8));
    g.fillEllipse (led);

    g.setColour (bypassed ? hl::colours::textDim : juce::Colours::white);
    g.setFont (10.5f);
    g.drawText (name, 12, 0, getWidth() - 14, getHeight(), juce::Justification::centredLeft, true);
}

void SlotComponent::mouseUp (const juce::MouseEvent& e)
{
    if (! getLocalBounds().contains (e.getPosition()))
        return;

    if (e.mods.isPopupMenu())
    {
        if (occupied && onContextMenu)
            onContextMenu();
    }
    else if (occupied && e.getPosition().x < 12)
    {
        if (onToggleBypass)
            onToggleBypass();
    }
    else if (onClick)
    {
        onClick();
    }
}

//==============================================================================
ChannelStripComponent::ChannelStripComponent (AudioEngine& e, StripOwner& o, int stripIndex)
    : engine (e), owner (o), index (stripIndex)
{
    addMouseListener (this, true);   // un clic en cualquier parte selecciona el canal

    nameLabel.setEditable (false, true, false);
    nameLabel.setJustificationType (juce::Justification::centred);
    nameLabel.setFont (juce::Font (juce::FontOptions (10.0f, juce::Font::bold)));
    nameLabel.setColour (juce::Label::textColourId, juce::Colours::white);
    nameLabel.setColour (juce::Label::backgroundColourId, hl::colours::header);
    nameLabel.onTextChange = [this]
    {
        engine.getStrip (index).name = nameLabel.getText();
        engine.touchRouting();
    };
    addAndMakeVisible (nameLabel);

    for (auto* b : { &inButton, &modeButton, &outButton })
    {
        b->setColour (juce::TextButton::buttonColourId, hl::colours::stripAlt);
        b->setColour (juce::TextButton::textColourOffId, hl::colours::text);
        b->setLookAndFeel (&smallButtons);
        addAndMakeVisible (*b);
    }

    inButton.onClick   = [this] { showInputMenu(); };
    outButton.onClick  = [this] { showOutputMenu(); };
    modeButton.onClick = [this] { toggleMode(); };

    // Indicador PFL exclusivamente visual: no crea buses ni modifica el routing.
    pflButton.setButtonText ("PFL");
    pflButton.setClickingTogglesState (true);
    pflButton.setColour (juce::TextButton::buttonColourId, hl::colours::stripAlt);
    pflButton.setColour (juce::TextButton::buttonOnColourId, juce::Colour (0xffd49a32));
    pflButton.setColour (juce::TextButton::textColourOffId, hl::colours::textDim);
    pflButton.setColour (juce::TextButton::textColourOnId, juce::Colours::black);
    pflButton.setLookAndFeel (&smallButtons);
    pflButton.onClick = [this] { pflVisualActive = pflButton.getToggleState(); };
    addAndMakeVisible (pflButton);

    muteButton.setButtonText ("MUTE");
    muteButton.setLookAndFeel (&smallButtons);
    muteButton.setClickingTogglesState (true);
    muteButton.setColour (juce::TextButton::buttonColourId, hl::colours::stripAlt);
    muteButton.setColour (juce::TextButton::buttonOnColourId, hl::colours::danger);
    muteButton.setColour (juce::TextButton::textColourOffId, hl::colours::text);
    muteButton.setColour (juce::TextButton::textColourOnId, juce::Colours::white);
    muteButton.onClick = [this]
    {
        engine.getStrip (index).muted.store (muteButton.getToggleState());
        engine.touchRouting();
    };
    addAndMakeVisible (muteButton);

    for (int i = 0; i < hl::maxSlotsPerStrip; ++i)
    {
        auto& s = slots[i];
        s.onClick = [this, i]
        {
            auto& st = engine.getStrip (index);

            if (i < st.slots.size())
                owner.requestOpenEditor (index, i);
            else
                owner.requestAddPlugin (index, &slots[i]);
        };
        s.onToggleBypass = [this, i]
        {
            auto& st = engine.getStrip (index);

            if (i < st.slots.size())
                engine.setBypassed (index, i, ! st.slots.getUnchecked (i)->bypassed.load());
        };
        s.onContextMenu = [this, i] { showSlotMenu (i); };
        addAndMakeVisible (s);
    }

    fader.setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
    fader.setTextBoxStyle (juce::Slider::TextBoxBelow, false, 44, 14);
    fader.setColour (juce::Slider::textBoxTextColourId, hl::colours::text);
    fader.setColour (juce::Slider::textBoxBackgroundColourId, juce::Colour (0xff151b22));
    fader.setColour (juce::Slider::textBoxOutlineColourId, hl::colours::outline);
    fader.setRange (minDb, maxDb, 0.1);
    fader.setValue (0.0, juce::dontSendNotification);
    fader.setDoubleClickReturnValue (true, 0.0);
    fader.setColour (juce::Slider::rotarySliderFillColourId, hl::colours::accentDim);
    fader.setColour (juce::Slider::rotarySliderOutlineColourId, hl::colours::outline);
    fader.setColour (juce::Slider::thumbColourId, juce::Colours::white);
    fader.setColour (juce::Slider::backgroundColourId, juce::Colours::black.withAlpha (0.5f));
    fader.onValueChange = [this]
    {
        const float db = (float) fader.getValue();
        engine.getStrip (index).outputGain.store (dbToGain (db));
        dbLabel.setText (db <= minDb + 0.05f ? juce::String (juce::CharPointer_UTF8 ("-\xe2\x88\x9e"))
                                              : juce::String (db, 1),
                         juce::dontSendNotification);
    };
    addAndMakeVisible (fader);
    gainInKnob.setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
    gainInKnob.setTextBoxStyle (juce::Slider::TextBoxBelow, false, 44, 14);
    gainInKnob.setColour (juce::Slider::textBoxTextColourId, hl::colours::text);
    gainInKnob.setColour (juce::Slider::textBoxBackgroundColourId, juce::Colour (0xff151b22));
    gainInKnob.setColour (juce::Slider::textBoxOutlineColourId, hl::colours::outline);
    gainInKnob.setRange (minDb, maxDb, 0.1);
    gainInKnob.setValue (0.0, juce::dontSendNotification);
    gainInKnob.setDoubleClickReturnValue (true, 0.0);
    gainInKnob.setColour (juce::Slider::rotarySliderFillColourId, hl::colours::accent);
    gainInKnob.setColour (juce::Slider::rotarySliderOutlineColourId, hl::colours::outline);
    gainInKnob.setColour (juce::Slider::thumbColourId, juce::Colours::white);
    gainInKnob.onValueChange = [this]
    {
        engine.getStrip (index).inputGain.store (dbToGain ((float) gainInKnob.getValue()));
    };
    addAndMakeVisible (gainInKnob);
    gainInLabel.setText ("GAIN IN", juce::dontSendNotification);
    gainInLabel.setJustificationType (juce::Justification::centred);
    gainInLabel.setFont (juce::FontOptions (8.0f, juce::Font::bold));
    gainInLabel.setColour (juce::Label::textColourId, hl::colours::textDim);
    addAndMakeVisible (gainInLabel);
    gainOutLabel.setText ("GAIN OUT", juce::dontSendNotification);
    gainOutLabel.setJustificationType (juce::Justification::centred);
    gainOutLabel.setFont (juce::FontOptions (8.0f, juce::Font::bold));
    gainOutLabel.setColour (juce::Label::textColourId, hl::colours::textDim);
    addAndMakeVisible (gainOutLabel);
    dbLabel.setJustificationType (juce::Justification::centred);
    dbLabel.setFont (juce::FontOptions (11.0f));
    dbLabel.setColour (juce::Label::textColourId, hl::colours::text);
    dbLabel.setText ("0.0", juce::dontSendNotification);
    addAndMakeVisible (dbLabel);

    addAndMakeVisible (inputMeter);
    addAndMakeVisible (meter);
    refreshState();
}

void ChannelStripComponent::paint (juce::Graphics& g)
{
    auto bounds = getLocalBounds().reduced (1);
    g.setColour (juce::Colour (0xff111820));
    g.fillRect (bounds);

    // Separadores verticales y cabecera de identificación por canal.
    g.setColour (juce::Colour (0xff2b3a46));
    g.drawRect (bounds, 1);
    g.setColour (juce::Colour (0xff1a2631));
    g.fillRect (bounds.removeFromTop (13));

    g.setColour (juce::Colour (0xff9aaab6));
    g.setFont (juce::FontOptions (9.0f, juce::Font::bold));
    g.drawText (juce::String (index + 1).paddedLeft ('0', 2),
                3, 1, juce::jmax (18, getWidth() - 6), 11,
                juce::Justification::centred);

    // Línea inferior de la cabecera.
    g.setColour (juce::Colour (0xff354654));
    g.drawHorizontalLine (13, 1.0f, (float) getWidth() - 1.0f);
}

void ChannelStripComponent::paintOverChildren (juce::Graphics& g)
{
    if (selected)
    {
        g.setColour (juce::Colours::white.withAlpha (0.9f));
        g.drawRect (getLocalBounds(), 2);
    }

    if (dragOver)
    {
        g.setColour (hl::colours::accent);
        g.drawRect (getLocalBounds(), 3);
        g.setColour (hl::colours::accent.withAlpha (0.12f));
        g.fillRect (getLocalBounds());
    }
}

void ChannelStripComponent::resized()
{
    auto area = getLocalBounds().reduced (2, 2);

    // Cabecera compacta con numero de canal y nombre editable.
    area.removeFromTop (11);
    nameLabel.setBounds (area.removeFromTop (19));
    area.removeFromTop (2);

    // Seccion de entrada: VU IN, ganancia y selector de entrada/modo.
    inputMeter.setBounds (area.removeFromTop (juce::jmin (104, area.getHeight() / 5)).reduced (5, 1));
    gainInLabel.setBounds (area.removeFromTop (10));
    gainInKnob.setBounds (area.removeFromTop (47).reduced (1, 0));
    inButton.setBounds (area.removeFromTop (18).reduced (1, 0));
    area.removeFromTop (2);
    modeButton.setBounds (area.removeFromTop (18).reduced (1, 0));
    area.removeFromTop (3);

    // Reservar abajo la salida; el rack de inserciones ocupa todo el centro.
    const int outputHeight = 18 + 3 + 98 + 3 + 10 + 47 + 3 + 19 + 2 + 17 + 3;
    auto outputArea = area.removeFromBottom (juce::jmin (area.getHeight(), outputHeight));
    area.removeFromBottom (3);

    const int slotCount = hl::maxSlotsPerStrip;
    const int slotGap = 2;
    const int slotHeight = slotCount > 0
        ? juce::jmax (12, (area.getHeight() - (slotCount - 1) * slotGap) / slotCount)
        : 12;

    for (auto& slot : slots)
    {
        slot.setBounds (area.removeFromTop (slotHeight).reduced (0, 1));
        area.removeFromTop (slotGap);
    }

    // Seccion de salida: selector OUT, VU OUT, ganancia, MUTE y PFL visual.
    outButton.setBounds (outputArea.removeFromTop (18).reduced (1, 0));
    outputArea.removeFromTop (3);
    meter.setBounds (outputArea.removeFromTop (98).reduced (5, 1));
    gainOutLabel.setBounds (outputArea.removeFromTop (10));
    fader.setBounds (outputArea.removeFromTop (47).reduced (1, 0));
    outputArea.removeFromTop (3);
    muteButton.setBounds (outputArea.removeFromTop (19).reduced (1, 0));
    outputArea.removeFromTop (2);
    pflButton.setBounds (outputArea.removeFromTop (17).reduced (1, 0));
}
 
void ChannelStripComponent::setSelected (bool shouldBeSelected)
{
    if (selected != shouldBeSelected)
    {
        selected = shouldBeSelected;
        repaint();
    }
}

void ChannelStripComponent::mouseDown (const juce::MouseEvent&)
{
    owner.requestSelect (index);
}

bool ChannelStripComponent::isInterestedInDragSource (const SourceDetails& details)
{
    return details.description.toString().startsWith ("AVBPLUGIN:");
}

void ChannelStripComponent::itemDragEnter (const SourceDetails&)
{
    dragOver = true;
    repaint();
}

void ChannelStripComponent::itemDragExit (const SourceDetails&)
{
    dragOver = false;
    repaint();
}

void ChannelStripComponent::itemDropped (const SourceDetails& details)
{
    dragOver = false;
    repaint();
    owner.requestDropPlugin (index, details.description.toString().fromFirstOccurrenceOf (":", false, false));
}

//==============================================================================
void ChannelStripComponent::updateMeters()
{
    auto& st = engine.getStrip (index);
    const int nc = st.numChannels.load();
    const float in0 = engine.takeInPeak (index, 0);
    const float in1 = nc == 2 ? engine.takeInPeak (index, 1) : 0.0f;
    const float out0 = engine.takeOutPeak (index, 0);
    const float out1 = nc == 2 ? engine.takeOutPeak (index, 1) : 0.0f;
    inputMeter.setLevels (in0, in1, nc);
    meter.setLevels (out0, out1, nc);
}

juce::String ChannelStripComponent::describeInput() const
{
    const auto& st = engine.getStrip (index);
    const int nc = st.numChannels.load();
    const int a = st.inputSource[0].load();
    const int b = st.inputSource[1].load();

    if (a < 0 && (nc == 1 || b < 0))
        return juce::String ("IN -");

    if (nc == 1)
        return "IN " + juce::String (a + 1);

    return "IN " + (a >= 0 ? juce::String (a + 1) : juce::String ("-")) + "/"
               + (b >= 0 ? juce::String (b + 1) : juce::String ("-"));
}

juce::String ChannelStripComponent::describeOutput() const
{
    const int nc = engine.getStrip (index).numChannels.load();
    juce::String text;

    for (int c = 0; c < nc; ++c)
    {
        juce::StringArray outs;

        for (int o = 0; o <= engine.getHighestRoutedOutput (index, c); ++o)
            if (engine.isOutputRouted (index, c, o))
                outs.add (juce::String (o + 1));

        juce::String part = outs.isEmpty() ? juce::String ("-")
                          : outs.size() <= 2 ? outs.joinIntoString (",")
                                             : juce::String (outs.size()) + " sal.";

        text += (c > 0 ? "/" : "") + part;
    }

    return (text == "-" || text == "-/-") ? juce::String ("OUT -") : "OUT " + text;
}

void ChannelStripComponent::refreshState()
{
    auto& st = engine.getStrip (index);

    if (! nameLabel.isBeingEdited() && nameLabel.getText() != st.name)
        nameLabel.setText (st.name, juce::dontSendNotification);

    const auto inText = describeInput();
    const auto outText = describeOutput();

    if (inButton.getButtonText() != inText)   inButton.setButtonText (inText);
    if (outButton.getButtonText() != outText) outButton.setButtonText (outText);

    const auto modeText = st.numChannels.load() == 2 ? juce::String ("STEREO") : juce::String ("MONO");

    if (modeButton.getButtonText() != modeText)
        modeButton.setButtonText (modeText);

    if (muteButton.getToggleState() != st.muted.load())
        muteButton.setToggleState (st.muted.load(), juce::dontSendNotification);

    if (! gainInKnob.isMouseButtonDown())
        gainInKnob.setValue (gainToDb (st.inputGain.load()), juce::dontSendNotification);

    if (! fader.isMouseButtonDown())
    {
        const float db = gainToDb (st.outputGain.load());
        if (std::abs ((float) fader.getValue() - db) > 0.05f)
            fader.setValue (db, juce::dontSendNotification);
        dbLabel.setText (db <= minDb + 0.05f ? juce::String (juce::CharPointer_UTF8 ("-\\xe2\\x88\\x9e"))
                                              : juce::String (db, 1),
                         juce::dontSendNotification);
    }

    for (int i = 0; i < hl::maxSlotsPerStrip; ++i)
    {
        if (i < st.slots.size())
        {
            auto* slot = st.slots.getUnchecked (i);
            slots[i].setContent (slot->name, true, slot->bypassed.load());
        }
        else
        {
            slots[i].setContent ({}, false, false);
        }
    }
}

//==============================================================================
void ChannelStripComponent::toggleMode()
{
    auto& st = engine.getStrip (index);
    engine.setStripChannels (index, st.numChannels.load() == 1 ? 2 : 1);
    refreshState();
}

void ChannelStripComponent::showInputMenu()
{
    auto& st = engine.getStrip (index);
    const int nc = st.numChannels.load();
    const int current = st.inputSource[0].load();
    const int numIn = juce::jmax (2, engine.getNumDeviceInputs(), current + 1);

    juce::PopupMenu menu;
    menu.addItem (1, hl::T ("Sin entrada"), true, current < 0);
    menu.addSeparator();

    for (int base = 0; base < numIn; base += 16)
    {
        const int last = juce::jmin (numIn, base + 16);
        juce::PopupMenu sub;

        for (int ch = base; ch < last; ++ch)
        {
            const auto text = nc == 2 ? juce::String (ch + 1) + " - " + juce::String (ch + 2)
                                      : juce::String (ch + 1);
            sub.addItem (100 + ch, text, true, ch == current);
        }

        menu.addSubMenu (hl::T ("Entradas ") + juce::String (base + 1) + " - " + juce::String (last), sub);
    }

    juce::Component::SafePointer<ChannelStripComponent> safe (this);

    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&inButton),
                        [safe] (int result)
                        {
                            if (safe == nullptr || result == 0)
                                return;

                            auto& eng = safe->engine;
                            const int idx = safe->index;
                            const int nch = eng.getStrip (idx).numChannels.load();

                            if (result == 1)
                            {
                                eng.setInputSource (idx, 0, -1);
                                eng.setInputSource (idx, 1, -1);
                            }
                            else
                            {
                                const int ch = result - 100;
                                eng.setInputSource (idx, 0, ch);
                                eng.setInputSource (idx, 1, nch == 2 ? ch + 1 : -1);
                            }

                            safe->refreshState();
                        });
}

void ChannelStripComponent::showOutputMenu()
{
    auto& st = engine.getStrip (index);
    const int nc = st.numChannels.load();

    int highest = 1;

    for (int c = 0; c < nc; ++c)
        highest = juce::jmax (highest, engine.getHighestRoutedOutput (index, c));

    const int numOut = juce::jmax (2, engine.getNumDeviceOutputs(), highest + 1);

    juce::PopupMenu menu;
    menu.addItem (1, hl::T ("Quitar todas las salidas"));
    menu.addSeparator();

    const int step = nc == 2 ? 2 : 1;

    for (int base = 0; base < numOut; base += 16)
    {
        const int last = juce::jmin (numOut, base + 16);
        juce::PopupMenu sub;

        for (int o = base; o < last; o += step)
        {
            if (nc == 2)
            {
                const bool ticked = engine.isOutputRouted (index, 0, o) && engine.isOutputRouted (index, 1, o + 1);
                sub.addItem (1000 + o, juce::String (o + 1) + " - " + juce::String (o + 2), true, ticked);
            }
            else
            {
                sub.addItem (1000 + o, juce::String (o + 1), true, engine.isOutputRouted (index, 0, o));
            }
        }

        menu.addSubMenu (hl::T ("Salidas ") + juce::String (base + 1) + " - " + juce::String (last), sub);
    }

    juce::Component::SafePointer<ChannelStripComponent> safe (this);

    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&outButton),
                        [safe] (int result)
                        {
                            if (safe == nullptr || result == 0)
                                return;

                            auto& eng = safe->engine;
                            const int idx = safe->index;
                            const int nch = eng.getStrip (idx).numChannels.load();

                            if (result == 1)
                            {
                                eng.clearOutputs (idx, 0);
                                eng.clearOutputs (idx, 1);
                            }
                            else if (nch == 2)
                            {
                                const int o = result - 1000;
                                const bool on = eng.isOutputRouted (idx, 0, o) && eng.isOutputRouted (idx, 1, o + 1);
                                eng.setOutputRouted (idx, 0, o, ! on);
                                eng.setOutputRouted (idx, 1, o + 1, ! on);
                            }
                            else
                            {
                                const int o = result - 1000;
                                eng.setOutputRouted (idx, 0, o, ! eng.isOutputRouted (idx, 0, o));
                            }

                            safe->refreshState();
                        });
}

void ChannelStripComponent::showSlotMenu (int slotIndex)
{
    auto& st = engine.getStrip (index);

    if (! juce::isPositiveAndBelow (slotIndex, st.slots.size()))
        return;

    const bool bypassed = st.slots.getUnchecked (slotIndex)->bypassed.load();

    juce::PopupMenu menu;
    menu.addItem (1, hl::T ("Abrir interfaz"));
    menu.addItem (2, hl::T ("Bypass"), true, bypassed);
    menu.addSeparator();
    menu.addItem (3, hl::T ("Subir"), slotIndex > 0);
    menu.addItem (4, hl::T ("Bajar"), slotIndex < st.slots.size() - 1);
    menu.addSeparator();
    menu.addItem (5, hl::T ("Quitar"));

    juce::Component::SafePointer<ChannelStripComponent> safe (this);

    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&slots[slotIndex]),
                        [safe, slotIndex, bypassed] (int result)
                        {
                            if (safe == nullptr || result == 0)
                                return;

                            auto& eng = safe->engine;
                            const int idx = safe->index;

                            switch (result)
                            {
                                case 1: safe->owner.requestOpenEditor (idx, slotIndex); break;
                                case 2: eng.setBypassed (idx, slotIndex, ! bypassed); break;
                                case 3: eng.moveSlot (idx, slotIndex, slotIndex - 1); break;
                                case 4: eng.moveSlot (idx, slotIndex, slotIndex + 1); break;
                                case 5: safe->owner.requestRemovePlugin (idx, slotIndex); break;
                                default: break;
                            }

                            safe->refreshState();
                        });
}

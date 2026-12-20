#pragma once

#include "AudioEngine.h"

namespace rackgain
{
    // Mismo rango que los knobs de los canales de OVERVIEW: -inf .. +12 dB
    constexpr float minDb = -60.0f;
    constexpr float maxDb = 12.0f;

    inline float dbToGain (float db)
    {
        return db <= minDb + 0.05f ? 0.0f : juce::Decibels::decibelsToGain (db);
    }

    inline float gainToDb (float gain)
    {
        return gain <= 0.0001f ? minDb : juce::jlimit (minDb, maxDb, juce::Decibels::gainToDecibels (gain));
    }
}

//==============================================================================
/** Medidor vertical con escala en dB, retencion de pico, lectura numerica y aviso de saturacion. */
class DbMeter : public juce::Component
{
public:
    static constexpr float topDb = 6.0f;
    static constexpr float bottomDb = -60.0f;

    void setChannels (int n)
    {
        numChannels = juce::jlimit (1, 2, n);
    }

    /** Picos lineales (0..1) leidos desde el motor. */
    void pushPeaks (float p0, float p1)
    {
        const float peaks[2] { p0, p1 };
        bool changed = false;

        for (int c = 0; c < 2; ++c)
        {
            const float db = juce::Decibels::gainToDecibels (peaks[c], -100.0f);
            const float next = juce::jmax (db, shownDb[c] - 3.0f);        // caida suave

            if (std::abs (next - shownDb[c]) > 0.05f)
                changed = true;

            shownDb[c] = next;

            if (db > holdDb[c])
            {
                holdDb[c] = db;
                holdAge[c] = 0;
                changed = true;
            }
            else if (++holdAge[c] > 60)                                   // ~2 s a 30 Hz
            {
                holdDb[c] = juce::jmax (-100.0f, holdDb[c] - 1.5f);
                changed = true;
            }

            if (peaks[c] > 1.0f && ! clipped[c])
            {
                clipped[c] = true;
                changed = true;
            }

            maxDb = juce::jmax (maxDb, db);
        }

        if (changed)
            repaint();
    }

    float getMaxPeakDb() const noexcept   { return maxDb; }

    void resetPeaks()
    {
        for (int c = 0; c < 2; ++c)
        {
            holdDb[c] = -100.0f;
            clipped[c] = false;
        }

        maxDb = -100.0f;
        repaint();
    }

    void mouseDown (const juce::MouseEvent&) override   { resetPeaks(); }

    void paint (juce::Graphics& g) override
    {
        const int barsWidth = numChannels * 12 + (numChannels + 1) * 2;
        auto all = getLocalBounds();
        auto bars = all.removeFromLeft (barsWidth).toFloat();
        auto scale = all;

        // Zona de lectura de saturacion (arriba)
        const float ledH = 6.0f;
        const auto ledArea = bars.removeFromTop (ledH + 2.0f);
        const auto track = bars.reduced (0.0f, 1.0f);

        g.setColour (juce::Colour (0xff050607));
        g.fillRect (bars);

        for (int c = 0; c < numChannels; ++c)
        {
            const float x = bars.getX() + 2.0f + (float) c * 14.0f;

            // LED de saturacion
            g.setColour (clipped[c] ? juce::Colour (0xffff3b30) : juce::Colour (0xff3a1210));
            g.fillRect (x, ledArea.getY() + 1.0f, 12.0f, ledH);

            // Barra
            const float pos = dbToProportion (shownDb[c]);
            const float h = pos * track.getHeight();
            const auto bar = juce::Rectangle<float> (x, track.getBottom() - h, 12.0f, h);

            juce::ColourGradient grad (juce::Colour (0xffe0463c), 0.0f, track.getY(),
                                       juce::Colour (0xff2bb35c), 0.0f, track.getBottom(), false);
            grad.addColour (dbToProportionInverse (0.0f), juce::Colour (0xffe0a030));
            grad.addColour (dbToProportionInverse (-12.0f), juce::Colour (0xff5ccf4a));
            g.setGradientFill (grad);
            g.fillRect (bar);

            // Retencion de pico
            if (holdDb[c] > bottomDb)
            {
                const float hy = track.getBottom() - dbToProportion (holdDb[c]) * track.getHeight();
                g.setColour (juce::Colours::white);
                g.fillRect (x, hy - 1.0f, 12.0f, 2.0f);
            }
        }

        // Marcas y numeros de escala
        g.setFont (juce::FontOptions (10.0f));

        for (float db : { 6.0f, 0.0f, -6.0f, -12.0f, -18.0f, -24.0f, -36.0f, -48.0f, -60.0f })
        {
            const float y = track.getBottom() - dbToProportion (db) * track.getHeight();

            g.setColour (juce::Colours::white.withAlpha (juce::exactlyEqual (db, 0.0f) ? 0.55f : 0.28f));
            g.drawHorizontalLine ((int) y, bars.getX(), bars.getRight());

            g.setColour (juce::exactlyEqual (db, 0.0f) ? juce::Colours::white : hl::colours::textDim);
            const auto text = db > 0.0f ? "+" + juce::String ((int) db) : (db <= bottomDb ? juce::String (juce::CharPointer_UTF8 ("-\xe2\x88\x9e")) : juce::String ((int) db));
            g.drawText (text, scale.getX() + 2, (int) y - 6, scale.getWidth() - 2, 12, juce::Justification::centredLeft);
        }
    }

private:
    static float dbToProportion (float db)
    {
        return juce::jlimit (0.0f, 1.0f, (db - bottomDb) / (topDb - bottomDb));
    }

    // Posicion en el degradado (0 = arriba) de un nivel en dB
    static double dbToProportionInverse (float db)
    {
        return (double) (1.0f - dbToProportion (db));
    }

    int numChannels = 1;
    float shownDb[2] { -100.0f, -100.0f };
    float holdDb[2] { -100.0f, -100.0f };
    int holdAge[2] { 0, 0 };
    bool clipped[2] { false, false };
    float maxDb = -100.0f;
};

//==============================================================================
/**
    Panel de ganancia de la capa RACK: fader con escala en dB, valor numerico
    editable (escribe el numero y pulsa Intro), medidor con marcas y lectura de pico.
    Hay uno para la entrada del canal y otro para la salida.
*/
class RackGainPanel : public juce::Component
{
public:
    enum class Kind { input, output };

    RackGainPanel (AudioEngine& e, Kind k) : engine (e), kind (k)
    {
        titleLabel.setText (kind == Kind::input ? hl::T ("ENTRADA") : hl::T ("SALIDA"), juce::dontSendNotification);
        titleLabel.setFont (juce::Font (juce::FontOptions (13.0f, juce::Font::bold)));
        titleLabel.setJustificationType (juce::Justification::centred);
        titleLabel.setColour (juce::Label::textColourId, juce::Colours::white);
        addAndMakeVisible (titleLabel);

        routeLabel.setFont (juce::FontOptions (11.0f));
        routeLabel.setJustificationType (juce::Justification::centred);
        routeLabel.setColour (juce::Label::textColourId, hl::colours::textDim);
        addAndMakeVisible (routeLabel);

        valueLabel.setEditable (false, true, false);
        valueLabel.setJustificationType (juce::Justification::centred);
        valueLabel.setFont (juce::Font (juce::FontOptions (15.0f, juce::Font::bold)));
        valueLabel.setColour (juce::Label::textColourId, juce::Colours::white);
        valueLabel.setColour (juce::Label::backgroundColourId, juce::Colour (0xff050607));
        valueLabel.setColour (juce::Label::outlineColourId, hl::colours::outline);
        valueLabel.setTooltip (hl::T ("Doble clic para escribir un valor en dB"));
        valueLabel.onTextChange = [this]
        {
            const auto text = valueLabel.getText().trim();
            const float db = (text.containsIgnoreCase ("inf") || text.contains (juce::CharPointer_UTF8 ("\xe2\x88\x9e")))
                                 ? rackgain::minDb
                                 : text.retainCharacters ("-+.0123456789,").replaceCharacter (',', '.').getFloatValue();
            fader.setValue (juce::jlimit (rackgain::minDb, maxDb(), db), juce::sendNotificationSync);
            refresh();
        };
        addAndMakeVisible (valueLabel);

        fader.setSliderStyle (juce::Slider::LinearVertical);
        fader.setTextBoxStyle (juce::Slider::NoTextBox, true, 0, 0);
        fader.setRange (rackgain::minDb, maxDb(), 0.1);
        fader.setValue (0.0, juce::dontSendNotification);
        fader.setDoubleClickReturnValue (true, 0.0);
        fader.setMouseDragSensitivity (250);
        fader.setColour (juce::Slider::trackColourId, hl::colours::accent);
        fader.setColour (juce::Slider::thumbColourId, juce::Colours::white);
        fader.setColour (juce::Slider::backgroundColourId, juce::Colours::black.withAlpha (0.55f));
        fader.onValueChange = [this]
        {
            const float db = (float) fader.getValue();
            auto& st = engine.getStrip (stripIndex);
            (kind == Kind::input ? st.inputGain : st.outputGain).store (rackgain::dbToGain (db));
            updateValueText (db);
        };
        addAndMakeVisible (fader);

        addAndMakeVisible (meter);

        peakLabel.setFont (juce::FontOptions (11.0f));
        peakLabel.setJustificationType (juce::Justification::centred);
        peakLabel.setColour (juce::Label::textColourId, hl::colours::textDim);
        peakLabel.setTooltip (hl::T ("Pico máximo. Clic sobre el medidor para reiniciarlo."));
        addAndMakeVisible (peakLabel);

        if (kind == Kind::output)
        {
            muteButton.setButtonText ("MUTE");
            muteButton.setClickingTogglesState (true);
            muteButton.setColour (juce::TextButton::buttonColourId, hl::colours::header);
            muteButton.setColour (juce::TextButton::buttonOnColourId, hl::colours::danger);
            muteButton.setColour (juce::TextButton::textColourOffId, hl::colours::text);
            muteButton.setColour (juce::TextButton::textColourOnId, juce::Colours::white);
            muteButton.onClick = [this]
            {
                engine.getStrip (stripIndex).muted.store (muteButton.getToggleState());
                engine.touchRouting();
            };
            addAndMakeVisible (muteButton);
        }
    }

    juce::Component& getFaderComponent()   { return fader; }
    juce::Component& getMuteComponent()    { return muteButton; }

    void setStrip (int index)
    {
        stripIndex = juce::jlimit (0, hl::maxStrips - 1, index);
        meter.resetPeaks();
        refresh();
    }

    /** Lee ganancia, mute y routing del motor (se llama unas veces por segundo). */
    void refresh()
    {
        auto& st = engine.getStrip (stripIndex);
        const int nc = st.numChannels.load();
        meter.setChannels (nc);

        if (! fader.isMouseButtonDown() && ! valueLabel.isBeingEdited())
        {
            const float db = rackgain::gainToDb ((kind == Kind::input ? st.inputGain : st.outputGain).load());

            if (std::abs ((float) fader.getValue() - db) > 0.05f)
                fader.setValue (db, juce::dontSendNotification);

            updateValueText (db);
        }

        if (kind == Kind::output && muteButton.getToggleState() != st.muted.load())
            muteButton.setToggleState (st.muted.load(), juce::dontSendNotification);

        const auto route = describeRoute (st, nc);

        if (routeLabel.getText() != route)
            routeLabel.setText (route, juce::dontSendNotification);

        const float peak = meter.getMaxPeakDb();
        const auto peakText = hl::T ("PICO ") + (peak <= -99.0f ? juce::String (juce::CharPointer_UTF8 ("-\xe2\x88\x9e")) : juce::String (peak, 1)) + " dB";

        if (peakLabel.getText() != peakText)
            peakLabel.setText (peakText, juce::dontSendNotification);

        peakLabel.setColour (juce::Label::textColourId, peak > 0.0f ? hl::colours::danger : hl::colours::textDim);
    }

    /** Consume los picos del motor. Debe llamarlo UN solo lector por canal (cada tick). */
    void updateMeters()
    {
        const int nc = engine.getStrip (stripIndex).numChannels.load();
        float p[2] { 0.0f, 0.0f };

        for (int c = 0; c < 2; ++c)
        {
            const float v = kind == Kind::input ? engine.takeInPeak (stripIndex, c) : engine.takeOutPeak (stripIndex, c);
            p[c] = c < nc ? v : 0.0f;
        }

        meter.pushPeaks (p[0], p[1]);
    }

    void paint (juce::Graphics& g) override
    {
        g.setColour (hl::colours::panel);
        g.fillRect (getLocalBounds());
        g.setColour (hl::colours::outline);
        g.drawRect (getLocalBounds(), 1);

        // Escala del fader, alineada con la posicion real de cada valor
        g.setFont (juce::FontOptions (10.0f));

        for (float db : { maxDb(), 6.0f, 0.0f, -6.0f, -12.0f, -24.0f, -36.0f, -48.0f, -60.0f })
        {
            const float y = (float) fader.getY() + fader.getPositionOfValue (db);
            const bool zero = juce::exactlyEqual (db, 0.0f);

            g.setColour (zero ? juce::Colours::white : hl::colours::textDim);
            const auto text = db > 0.0f ? "+" + juce::String ((int) db)
                                        : (db <= rackgain::minDb ? juce::String (juce::CharPointer_UTF8 ("-\xe2\x88\x9e")) : juce::String ((int) db));
            g.drawText (text, fader.getX() - 28, (int) y - 6, 26, 12, juce::Justification::centredRight);

            g.setColour (juce::Colours::white.withAlpha (zero ? 0.5f : 0.22f));
            g.drawHorizontalLine ((int) y, (float) fader.getX() - 1.0f, (float) fader.getX() + 4.0f);
        }
    }

    void resized() override
    {
        auto r = getLocalBounds().reduced (4);
        titleLabel.setBounds (r.removeFromTop (20));
        routeLabel.setBounds (r.removeFromTop (16));
        r.removeFromTop (4);
        valueLabel.setBounds (r.removeFromTop (26));
        r.removeFromTop (6);

        if (kind == Kind::output)
        {
            muteButton.setBounds (r.removeFromBottom (28));
            r.removeFromBottom (6);
        }

        peakLabel.setBounds (r.removeFromBottom (18));
        r.removeFromBottom (4);

        // Cuerpo: escala + fader a la izquierda, medidor con su escala a la derecha
        auto body = r;
        body.removeFromLeft (28);                                   // numeros de la escala del fader
        fader.setBounds (body.removeFromLeft (32));
        body.removeFromLeft (6);
        meter.setBounds (body);
    }

private:
    static float maxDb() noexcept   { return rackgain::maxDb; }

    void updateValueText (float db)
    {
        const auto text = db <= rackgain::minDb + 0.05f ? juce::String (juce::CharPointer_UTF8 ("-\xe2\x88\x9e")) + " dB"
                                                       : juce::String (db, 1) + " dB";

        if (valueLabel.getText() != text && ! valueLabel.isBeingEdited())
            valueLabel.setText (text, juce::dontSendNotification);
    }

    juce::String describeRoute (const Strip&, int nc) const
    {
        if (kind == Kind::input)
        {
            const int a = engine.getStrip (stripIndex).inputSource[0].load();
            const int b = engine.getStrip (stripIndex).inputSource[1].load();

            if (nc == 2)
                return "IN " + (a >= 0 ? juce::String (a + 1) : juce::String ("-")) + " / " + (b >= 0 ? juce::String (b + 1) : juce::String ("-"));

            return a >= 0 ? "IN " + juce::String (a + 1) : juce::String ("IN -");
        }

        juce::StringArray outs;

        for (int c = 0; c < nc; ++c)
            for (int o = 0; o <= engine.getHighestRoutedOutput (stripIndex, c); ++o)
                if (engine.isOutputRouted (stripIndex, c, o))
                    outs.addIfNotAlreadyThere (juce::String (o + 1));

        return outs.isEmpty() ? juce::String ("OUT -")
                              : (outs.size() <= 3 ? "OUT " + outs.joinIntoString (",") : "OUT x" + juce::String (outs.size()));
    }

    AudioEngine& engine;
    const Kind kind;
    int stripIndex = 0;

    juce::Label titleLabel, routeLabel, valueLabel, peakLabel;
    juce::Slider fader;
    juce::TextButton muteButton;
    DbMeter meter;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (RackGainPanel)
};

#pragma once

#include "AudioEngine.h"
#include <vector>

//==============================================================================
/** Lo que un canal necesita pedirle a la ventana principal. */
class StripOwner
{
public:
    virtual ~StripOwner() = default;

    virtual void requestAddPlugin (int stripIndex, juce::Component* anchor) = 0;
    virtual void requestOpenEditor (int stripIndex, int slotIndex) = 0;
    virtual void requestRemovePlugin (int stripIndex, int slotIndex) = 0;
    virtual void requestSelect (int stripIndex) = 0;
    virtual void requestDropPlugin (int stripIndex, const juce::String& pluginIdentifier) = 0;
};

//==============================================================================
/** Botones planos y pequeños para los canales estrechos. */
class SmallButtonLookAndFeel : public juce::LookAndFeel_V4
{
public:
    juce::Font getTextButtonFont (juce::TextButton&, int) override
    {
        return juce::Font (juce::FontOptions (10.5f));
    }

    void drawButtonBackground (juce::Graphics& g, juce::Button& b, const juce::Colour& background,
                               bool isMouseOver, bool isButtonDown) override
    {
        auto c = background;

        if (isButtonDown)        c = c.brighter (0.25f);
        else if (isMouseOver)    c = c.brighter (0.10f);

        const auto r = b.getLocalBounds().toFloat().reduced (0.5f);
        g.setColour (c);
        g.fillRect (r);
        g.setColour (hl::colours::outline);
        g.drawRect (r, 1.0f);
    }
};

//==============================================================================
/** Medidor de nivel de 1 o 2 canales. */
class MeterBar : public juce::Component
{
public:
    void setLevels (float peak0, float peak1, int channels);
    void paint (juce::Graphics&) override;

private:
    float level[2] { 0.0f, 0.0f };
    float shownLevel[2] { 0.0f, 0.0f };
    int numChannels = 1;
};

//==============================================================================
/** Una casilla de plugin dentro del canal. */
class SlotComponent : public juce::Component
{
public:
    void setContent (const juce::String& pluginName, bool isOccupied, bool isBypassed);
    void paint (juce::Graphics&) override;
    void mouseUp (const juce::MouseEvent&) override;

    std::function<void()> onClick;        // abrir interfaz o biblioteca
    std::function<void()> onToggleBypass;
    std::function<void()> onContextMenu;

private:
    juce::String name;
    bool occupied = false, bypassed = false;
};

//==============================================================================
class ChannelStripComponent : public juce::Component,
                              public juce::DragAndDropTarget
{
public:
    ChannelStripComponent (AudioEngine&, StripOwner&, int stripIndex);

    int getIndex() const noexcept   { return index; }
    void setSelected (bool shouldBeSelected);

    /** Actualiza medidores (barato, se llama en cada tick). */
    void updateMeters();
    /** Actualiza textos y estados desde el motor. */
    void refreshState();

    // --- MIDI ---
    struct MidiControl { juce::String kind; juce::Component* component; };
    /** Controles asignables a un mando MIDI: in, out, mute, select y las casillas "slotN". */
    std::vector<MidiControl> getMidiControls();
    /** Aplica un mensaje MIDI a uno de ellos (kind: in, out, mute o select). */
    void applyMidi (const juce::String& kind, float value01, bool isNote);

    void paint (juce::Graphics&) override;
    void paintOverChildren (juce::Graphics&) override;
    void resized() override;
    void mouseDown (const juce::MouseEvent&) override;

    // DragAndDropTarget: se puede soltar aqui un plugin de la biblioteca.
    bool isInterestedInDragSource (const SourceDetails&) override;
    void itemDragEnter (const SourceDetails&) override;
    void itemDragExit (const SourceDetails&) override;
    void itemDropped (const SourceDetails&) override;

private:
    void showInputMenu();
    void showOutputMenu();
    void showSlotMenu (int slotIndex);
    void toggleMode();
    juce::String describeInput() const;
    juce::String describeOutput() const;

    SmallButtonLookAndFeel smallButtons;   // se declara primero: se destruye al final
    AudioEngine& engine;
    StripOwner& owner;
    const int index;
    bool selected = false;
    bool dragOver = false;

    juce::Label nameLabel;
    juce::TextButton inButton, modeButton, outButton, muteButton;
    SlotComponent slots[hl::maxSlotsPerStrip];
    juce::Slider fader, gainInKnob;
    juce::Label dbLabel, gainInLabel, gainOutLabel;
    MeterBar inputMeter, meter;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (ChannelStripComponent)
};

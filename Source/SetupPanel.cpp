#include "SetupPanel.h"

namespace
{
    constexpr int channelPresets[7] = { 16, 32, 48, 64, 96, 100, 128 };

    void styleTitle (juce::Label& l, const juce::String& text)
    {
        l.setText (text, juce::dontSendNotification);
        l.setFont (juce::Font (juce::FontOptions (13.0f, juce::Font::bold)));
        l.setColour (juce::Label::textColourId, hl::colours::accent);
    }

    void styleInfo (juce::Label& l)
    {
        l.setFont (juce::FontOptions (12.5f));
        l.setColour (juce::Label::textColourId, hl::colours::textDim);
        l.setMinimumHorizontalScale (1.0f);
    }

    void styleButton (juce::TextButton& b, const juce::String& text)
    {
        b.setButtonText (text);
        b.setColour (juce::TextButton::buttonColourId, hl::colours::header);
        b.setColour (juce::TextButton::textColourOffId, hl::colours::text);
    }
}

SetupPanel::SetupPanel (juce::AudioDeviceManager& dm)
    : deviceManager (dm),
      selector (dm, 0, hl::maxDeviceChannels, 0, hl::maxDeviceChannels, false, false, false, false)
{
    styleTitle (audioTitle, hl::T ("AUDIO"));
    styleTitle (channelsTitle, hl::T ("NÚMERO DE CANALES"));
    styleTitle (sessionTitle, hl::T ("SESIÓN"));
    styleTitle (pluginsTitle, hl::T ("PLUGINS"));
    styleInfo (channelsInfo);
    styleInfo (sessionInfo);
    styleInfo (pluginsInfo);

    for (auto* l : { &audioTitle, &channelsTitle, &sessionTitle, &pluginsTitle,
                     &channelsInfo, &sessionInfo, &pluginsInfo })
        addAndMakeVisible (*l);

    // JUCE expone WASAPI Shared y Exclusive como tipos de dispositivo separados.
    // El selector permite cambiar entre ambos sin reiniciar AVBLiveRack.
    wasapiModeLabel.setText ("MODO WASAPI", juce::dontSendNotification);
    styleInfo (wasapiModeLabel);
    addAndMakeVisible (wasapiModeLabel);

    auto& deviceTypes = deviceManager.getAvailableDeviceTypes();
    bool hasWasapiShared = false;
    bool hasWasapiExclusive = false;
    for (auto* type : deviceTypes)
    {
        const auto typeName = type->getTypeName();
        if (typeName == "Windows Audio")
        {
            wasapiModeBox.addItem ("Shared (compartido)", 1);
            hasWasapiShared = true;
        }
        else if (typeName == "Windows Audio (Exclusive Mode)")
        {
            wasapiModeBox.addItem ("Exclusive (exclusivo)", 2);
            hasWasapiExclusive = true;
        }
    }

    if (hasWasapiShared || hasWasapiExclusive)
    {
        const auto currentType = deviceManager.getCurrentAudioDeviceType();
        if (currentType == "Windows Audio")
            wasapiModeBox.setSelectedId (1, juce::dontSendNotification);
        else if (currentType == "Windows Audio (Exclusive Mode)")
            wasapiModeBox.setSelectedId (2, juce::dontSendNotification);
        else
            wasapiModeBox.setSelectedId (hasWasapiShared ? 1 : 2, juce::dontSendNotification);

        wasapiModeBox.onChange = [this]
        {
            const auto id = wasapiModeBox.getSelectedId();
            const auto typeName = id == 1 ? juce::String ("Windows Audio")
                                          : juce::String ("Windows Audio (Exclusive Mode)");
            deviceManager.setCurrentAudioDeviceType (typeName, true);
        };
        addAndMakeVisible (wasapiModeBox);
    }
    else
    {
        wasapiModeLabel.setVisible (false);
        wasapiModeBox.setVisible (false);
    }

    selector.setSize (540, 760);
    selectorViewport.setViewedComponent (&selector, false);
    selectorViewport.setScrollBarsShown (true, false);
    addAndMakeVisible (selectorViewport);

    styleButton (allChannelsButton, hl::T ("Activar todos los canales de la interfaz"));
    allChannelsButton.onClick = [this]
    {
        auto* device = deviceManager.getCurrentAudioDevice();

        if (device == nullptr)
        {
            juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon,
                                                    hl::T ("Audio"),
                                                    hl::T ("Primero selecciona y abre un dispositivo de audio."));
            return;
        }

        // Activar solo los canales que el driver realmente ofrece.
        // Solicitar 128 canales a WASAPI/DirectSound suele provocar que el
        // dispositivo rechace la configuracion y se quede sin abrir.
        const int availableInputs  = juce::jmin (hl::maxDeviceChannels, device->getInputChannelNames().size());
        const int availableOutputs = juce::jmin (hl::maxDeviceChannels, device->getOutputChannelNames().size());
        auto setup = deviceManager.getAudioDeviceSetup();
        setup.useDefaultInputChannels = false;
        setup.useDefaultOutputChannels = false;
        setup.inputChannels.clear();
        setup.outputChannels.clear();
        setup.inputChannels.setRange (0, availableInputs, true);
        setup.outputChannels.setRange (0, availableOutputs, true);

        const auto error = deviceManager.setAudioDeviceSetup (setup, true);
        if (error.isNotEmpty())
            juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon,
                                                    hl::T ("No se pudo abrir el dispositivo"),
                                                    error);
    };
    addAndMakeVisible (allChannelsButton);

    for (int i = 0; i < 7; ++i)
    {
        styleButton (channelButtons[i], juce::String (channelPresets[i]));
        channelButtons[i].onClick = [this, i] { if (onNumStrips) onNumStrips (channelPresets[i]); };
        addAndMakeVisible (channelButtons[i]);
    }

    styleButton (newButton,    hl::T ("Nueva"));
    styleButton (openButton,   hl::T ("Abrir..."));
    styleButton (saveButton,   hl::T ("Guardar"));
    styleButton (saveAsButton, hl::T ("Guardar como..."));
    styleButton (rescanButton, hl::T ("Buscar plugins nuevos"));

    newButton.onClick    = [this] { if (onNewSession)    onNewSession(); };
    openButton.onClick   = [this] { if (onOpenSession)   onOpenSession(); };
    saveButton.onClick   = [this] { if (onSaveSession)   onSaveSession(); };
    saveAsButton.onClick = [this] { if (onSaveSessionAs) onSaveSessionAs(); };
    rescanButton.onClick = [this] { if (onRescan)        onRescan(); };

    for (auto* b : { &newButton, &openButton, &saveButton, &saveAsButton, &rescanButton })
        addAndMakeVisible (*b);

    pluginsInfo.setText (hl::T ("La biblioteca se actualiza sola al arrancar. Pulsa el botón solo si acabas de instalar un plugin."),
                         juce::dontSendNotification);

    // --- MIDI ---
    styleTitle (midiTitle, hl::T ("MIDI · CONTROLADOR AKAI"));
    styleInfo (midiInfo);
    styleInfo (midiActivity);
    midiOutLabel.setText (hl::T ("Salida (LEDs):"), juce::dontSendNotification);
    midiOutLabel.setColour (juce::Label::textColourId, hl::colours::text);
    styleButton (midiRefreshButton, hl::T ("Actualizar lista"));
    styleButton (midiClearButton, hl::T ("Borrar asignaciones"));
    midiRefreshButton.onClick = [this] { refreshMidiDevices(); };
    midiClearButton.onClick = [this] { if (onClearMidi) onClearMidi(); };
    midiOutBox.onChange = [this]
    {
        const int id = midiOutBox.getSelectedId();

        if (onMidiOutput)
            onMidiOutput (id >= 2 && id - 2 < midiOutputs.size() ? midiOutputs[id - 2].identifier : juce::String());
    };

    midiPickupButton.setButtonText (hl::T ("Recogida de valor: el mando no actúa hasta alcanzar el valor actual (evita saltos de volumen)"));
    midiPickupButton.setToggleState (true, juce::dontSendNotification);
    midiPickupButton.onClick = [this] { if (onMidiPickup) onMidiPickup (midiPickupButton.getToggleState()); };
    addAndMakeVisible (midiPickupButton);

    for (auto* c : std::initializer_list<juce::Component*> { &midiTitle, &midiInfo, &midiActivity, &midiOutLabel,
                                                              &midiOutBox, &midiRefreshButton, &midiClearButton })
        addAndMakeVisible (*c);

    midiInfo.setText (hl::T ("Activa tu controlador y pulsa MIDI (arriba) para asignar controles."), juce::dontSendNotification);
    refreshMidiDevices();
}

void SetupPanel::refreshMidiDevices()
{
    midiInputButtons.clear();
    midiInputs = juce::MidiInput::getAvailableDevices();
    midiOutputs = juce::MidiOutput::getAvailableDevices();

    for (const auto& d : midiInputs)
    {
        auto b = std::make_unique<juce::ToggleButton> (d.name);
        b->setToggleState (deviceManager.isMidiInputDeviceEnabled (d.identifier), juce::dontSendNotification);
        b->onClick = [this, id = d.identifier, raw = b.get()]
        {
            deviceManager.setMidiInputDeviceEnabled (id, raw->getToggleState());
        };
        addAndMakeVisible (*b);
        midiInputButtons.push_back (std::move (b));
    }

    const auto keep = midiOutBox.getSelectedId() >= 2 && midiOutBox.getSelectedId() - 2 < midiOutputs.size()
                          ? midiOutputs[midiOutBox.getSelectedId() - 2].identifier : juce::String();

    midiOutBox.clear (juce::dontSendNotification);
    midiOutBox.addItem (hl::T ("(sin salida)"), 1);

    for (int i = 0; i < midiOutputs.size(); ++i)
        midiOutBox.addItem (midiOutputs[i].name, i + 2);

    setMidiOutputSelection (keep);
    resized();
}

void SetupPanel::setMidiPickup (bool enabled)
{
    midiPickupButton.setToggleState (enabled, juce::dontSendNotification);
}

void SetupPanel::setMidiOutputSelection (const juce::String& identifier)
{
    int id = 1;

    for (int i = 0; i < midiOutputs.size(); ++i)
        if (identifier.isNotEmpty() && midiOutputs[i].identifier == identifier)
            id = i + 2;

    midiOutBox.setSelectedId (id, juce::dontSendNotification);
}

void SetupPanel::setMidiInfo (int numBindings)
{
    midiInfo.setText (juce::String (numBindings) + hl::T (" asignaciones MIDI guardadas. Marca tu controlador, pulsa MIDI (arriba), haz clic en un control y mueve o pulsa algo del Akai."),
                      juce::dontSendNotification);
}

void SetupPanel::setMidiActivity (const juce::String& text)
{
    midiActivity.setText (hl::T ("Último mensaje recibido: ") + text, juce::dontSendNotification);
}

void SetupPanel::setInfo (const juce::String& sessionName, int numStrips)
{
    channelsInfo.setText (hl::T ("Ahora hay ") + juce::String (numStrips) + hl::T (" canales (máximo ")
                              + juce::String (hl::maxStrips) + ")", juce::dontSendNotification);
    sessionInfo.setText (sessionName.isEmpty() ? hl::T ("Sesión sin guardar (se autoguarda al cerrar)")
                                               : hl::T ("Archivo: ") + sessionName,
                         juce::dontSendNotification);
}

void SetupPanel::paint (juce::Graphics& g)
{
    g.fillAll (hl::colours::panel);
    g.setColour (hl::colours::outline);
    g.drawVerticalLine (580, 10.0f, (float) getHeight() - 10.0f);
}

void SetupPanel::resized()
{
    auto area = getLocalBounds().reduced (14);

    // Columna izquierda: audio
    auto left = area.removeFromLeft (550);
    audioTitle.setBounds (left.removeFromTop (22));
    auto wasapiRow = left.removeFromTop (30);
    wasapiModeLabel.setBounds (wasapiRow.removeFromLeft (105));
    wasapiModeBox.setBounds (wasapiRow.removeFromLeft (230).reduced (0, 2));
    left.removeFromTop (4);
    allChannelsButton.setBounds (left.removeFromBottom (30));
    left.removeFromBottom (6);
    selectorViewport.setBounds (left);
    selector.setSize (juce::jmax (300, selectorViewport.getMaximumVisibleWidth()), selector.getHeight());

    // Columna derecha
    area.removeFromLeft (36);
    auto right = area;
    const int rowH = 30;

    channelsTitle.setBounds (right.removeFromTop (22));
    {
        auto row = right.removeFromTop (rowH);
        for (auto& b : channelButtons)
        {
            b.setBounds (row.removeFromLeft (64));
            row.removeFromLeft (6);
        }
    }
    channelsInfo.setBounds (right.removeFromTop (22));

    right.removeFromTop (24);
    sessionTitle.setBounds (right.removeFromTop (22));
    {
        auto row = right.removeFromTop (rowH);
        for (auto* b : { &newButton, &openButton, &saveButton })
        {
            b->setBounds (row.removeFromLeft (100));
            row.removeFromLeft (6);
        }
        saveAsButton.setBounds (row.removeFromLeft (130));
    }
    sessionInfo.setBounds (right.removeFromTop (22));

    right.removeFromTop (24);
    pluginsTitle.setBounds (right.removeFromTop (22));
    rescanButton.setBounds (right.removeFromTop (rowH).removeFromLeft (190));
    pluginsInfo.setBounds (right.removeFromTop (40));

    right.removeFromTop (18);
    midiTitle.setBounds (right.removeFromTop (22));
    midiInfo.setBounds (right.removeFromTop (34));

    for (auto& b : midiInputButtons)
        b->setBounds (right.removeFromTop (24).removeFromLeft (360));

    if (midiInputButtons.empty())
        right.removeFromTop (6);

    {
        auto row = right.removeFromTop (rowH).reduced (0, 2);
        midiOutLabel.setBounds (row.removeFromLeft (100));
        midiOutBox.setBounds (row.removeFromLeft (260));
    }
    {
        auto row = right.removeFromTop (rowH);
        midiRefreshButton.setBounds (row.removeFromLeft (140));
        row.removeFromLeft (6);
        midiClearButton.setBounds (row.removeFromLeft (170));
    }
    midiPickupButton.setBounds (right.removeFromTop (26));
    midiActivity.setBounds (right.removeFromTop (22));
}

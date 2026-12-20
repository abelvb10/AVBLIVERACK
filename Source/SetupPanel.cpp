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

SetupPanel::SetupPanel (juce::AudioDeviceManager& dm, MidiMappingManager& mm)
    : deviceManager (dm), midiManager (mm),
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


    styleTitle (midiTitle, "MIDI · CONTROLADOR UNIVERSAL");
    addAndMakeVisible (midiTitle);
    midiDeviceBox.setTextWhenNothingSelected ("Selecciona una entrada MIDI");
    addAndMakeVisible (midiDeviceBox);
    midiTargetBox.setTextWhenNothingSelected ("Selecciona la función a controlar");
    addAndMakeVisible (midiTargetBox);
    for (auto* b : { &midiRefreshButton, &midiConnectButton, &midiLearnButton, &midiCancelButton,
                     &midiRemoveButton, &midiSaveButton, &midiLoadButton })
    {
        styleButton (*b, b->getButtonText());
        addAndMakeVisible (*b);
    }
    styleInfo (midiStatus);
    midiStatus.setText ("Desconectado · selecciona un controlador", juce::dontSendNotification);
    addAndMakeVisible (midiStatus);
    midiMappingsView.setMultiLine (true);
    midiMappingsView.setReadOnly (true);
    midiMappingsView.setScrollbarsShown (true);
    midiMappingsView.setColour (juce::TextEditor::backgroundColourId, juce::Colour (0xff111820));
    midiMappingsView.setColour (juce::TextEditor::textColourId, hl::colours::text);
    addAndMakeVisible (midiMappingsView);
    midiRefreshButton.onClick = [this] { refreshMidiDevices(); };
    midiConnectButton.onClick = [this]
    {
        if (midiManager.isDeviceOpen())
        {
            midiManager.closeDevice();
            midiConnectButton.setButtonText ("Conectar");
            midiStatus.setText ("Desconectado", juce::dontSendNotification);
        }
        else
        {
            const int index = midiDeviceBox.getSelectedId() - 1;
            const auto ids = midiManager.getAvailableDeviceIdentifiers();
            if (juce::isPositiveAndBelow (index, ids.size()) && midiManager.openDevice (ids[index]))
            {
                midiConnectButton.setButtonText ("Desconectar");
                midiStatus.setText ("Conectado: " + midiManager.getOpenedDeviceName(), juce::dontSendNotification);
            }
            else midiStatus.setText ("No se pudo abrir la entrada MIDI", juce::dontSendNotification);
        }
    };
    midiLearnButton.onClick = [this]
    {
        if (! midiManager.isDeviceOpen() || midiTargetBox.getText().isEmpty())
        {
            midiStatus.setText ("Conecta un controlador y selecciona una función", juce::dontSendNotification);
            return;
        }
        midiManager.beginLearn (midiTargetBox.getText());
        midiStatus.setText ("MIDI LEARN activo · mueve un fader o pulsa un botón", juce::dontSendNotification);
    };
    midiCancelButton.onClick = [this] { midiManager.cancelLearn(); midiStatus.setText ("Aprendizaje cancelado", juce::dontSendNotification); };
    midiRemoveButton.onClick = [this]
    {
        const auto maps = midiManager.getMappings();
        if (! maps.empty()) midiManager.removeMapping ((int) maps.size() - 1);
        refreshMidiMappings();
    };
    midiSaveButton.onClick = [this]
    {
        juce::XmlElement root ("AVBLIVE_MIDI_PROFILE");
        midiManager.saveToXml (root);
        const auto file = juce::File::getSpecialLocation (juce::File::userDocumentsDirectory).getChildFile ("AVBLiveRack-MIDI.xml");
        midiStatus.setText (root.writeTo (file) ? "Perfil guardado en Documentos" : "Error al guardar perfil", juce::dontSendNotification);
    };
    midiLoadButton.onClick = [this]
    {
        const auto file = juce::File::getSpecialLocation (juce::File::userDocumentsDirectory).getChildFile ("AVBLiveRack-MIDI.xml");
        auto xml = juce::XmlDocument::parse (file);
        if (xml != nullptr)
        {
            midiManager.restoreFromXml (*xml);
            midiStatus.setText ("Perfil MIDI cargado", juce::dontSendNotification);
            refreshMidiMappings();
        }
        else midiStatus.setText ("No se encuentra el perfil en Documentos", juce::dontSendNotification);
    };
    refreshMidiDevices();
    rebuildMidiTargets();
    startTimerHz (8);

    pluginsInfo.setText (hl::T ("La biblioteca se actualiza sola al arrancar. Pulsa el botón solo si acabas de instalar un plugin."),
                         juce::dontSendNotification);
}

void SetupPanel::setInfo (const juce::String& sessionName, int numStrips)
{
    knownStripCount = numStrips;
    rebuildMidiTargets();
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

    right.removeFromTop (10);
    midiTitle.setBounds (right.removeFromTop (22));
    auto midiRow = right.removeFromTop (27);
    midiDeviceBox.setBounds (midiRow.removeFromLeft (juce::jmax (150, midiRow.getWidth() - 190)));
    midiRefreshButton.setBounds (midiRow.removeFromLeft (90));
    midiConnectButton.setBounds (midiRow.removeFromLeft (96));
    right.removeFromTop (3);
    midiTargetBox.setBounds (right.removeFromTop (27));
    right.removeFromTop (3);
    auto midiButtons = right.removeFromTop (27);
    midiLearnButton.setBounds (midiButtons.removeFromLeft (105));
    midiCancelButton.setBounds (midiButtons.removeFromLeft (88));
    midiRemoveButton.setBounds (midiButtons.removeFromLeft (110));
    midiStatus.setBounds (right.removeFromTop (22));
    auto profileButtons = right.removeFromTop (25);
    midiSaveButton.setBounds (profileButtons.removeFromLeft (120));
    midiLoadButton.setBounds (profileButtons.removeFromLeft (120));
    midiMappingsView.setBounds (right);
}

void SetupPanel::refreshMidiDevices()
{
    midiDeviceBox.clear (juce::dontSendNotification);
    const auto names = midiManager.getAvailableDeviceNames();
    for (int i = 0; i < names.size(); ++i)
        midiDeviceBox.addItem (names[i], i + 1);
    if (! names.isEmpty()) midiDeviceBox.setSelectedId (1, juce::dontSendNotification);
}

void SetupPanel::rebuildMidiTargets()
{
    midiTargetBox.clear (juce::dontSendNotification);
    int id = 1;
    midiTargetBox.addSectionHeading ("MUTE");
    for (int i = 0; i < knownStripCount; ++i)
        midiTargetBox.addItem ("Canal " + juce::String (i + 1) + " · MUTE", id++);
    midiTargetBox.addSectionHeading ("FADER DE SALIDA");
    for (int i = 0; i < knownStripCount; ++i)
        midiTargetBox.addItem ("Canal " + juce::String (i + 1) + " · FADER", id++);
    midiTargetBox.addSectionHeading ("GANANCIA DE ENTRADA");
    for (int i = 0; i < knownStripCount; ++i)
        midiTargetBox.addItem ("Canal " + juce::String (i + 1) + " · GAIN IN", id++);
}

void SetupPanel::refreshMidiMappings()
{
    const auto maps = midiManager.getMappings();
    juce::String lines;
    for (int i = 0; i < (int) maps.size(); ++i)
    {
        const auto& m = maps[(size_t) i];
        lines += juce::String (i + 1) + ". " + m.target + "  <-  "
               + (m.messageType == 0 ? "CC " : "NOTE ") + juce::String (m.number)
               + " · CH " + juce::String (m.channel) + "\n";
    }
    midiMappingsView.setText (lines.isEmpty() ? "Sin asignaciones. Pulsa MIDI LEARN y mueve un control." : lines,
                              juce::dontSendNotification);
    if (midiManager.isLearning())
        midiStatus.setText ("MIDI LEARN activo · esperando mensaje...", juce::dontSendNotification);
    else if (midiManager.getLastMessage().isNotEmpty())
        midiStatus.setText ((midiManager.isDeviceOpen() ? "Conectado · " : "Desconectado · ")
                            + midiManager.getLastMessage(), juce::dontSendNotification);
}

void SetupPanel::timerCallback()
{
    refreshMidiMappings();
}

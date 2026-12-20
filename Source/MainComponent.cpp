#include "MainComponent.h"
#include <algorithm>

namespace
{
    juce::File makeDataDir()
    {
        const auto base = juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory);
        const auto dir = base.getChildFile ("AVBLiveRack");
        const auto old = base.getChildFile ("VST3LiveHost");

        // Si venimos de la version anterior, reaprovechamos la biblioteca de plugins y el audio.
        if (! dir.exists() && old.isDirectory())
        {
            dir.createDirectory();

            for (const char* name : { "plugins.xml", "audio.xml" })
                old.getChildFile (name).copyFileTo (dir.getChildFile (name));
        }

        dir.createDirectory();
        return dir;
    }

    void styleTab (juce::TextButton& b, const juce::String& text)
    {
        b.setButtonText (text);
        b.setClickingTogglesState (true);
        b.setRadioGroupId (4711);
        b.setColour (juce::TextButton::buttonColourId, hl::colours::header);
        b.setColour (juce::TextButton::buttonOnColourId, hl::colours::accent);
        b.setColour (juce::TextButton::textColourOffId, hl::colours::text);
        b.setColour (juce::TextButton::textColourOnId, juce::Colours::white);
    }
}

//==============================================================================
MainComponent::MainComponent()
    : dataDir (makeDataDir()),
      library (formatManager, dataDir),
      libraryPanel (library, [this] (const juce::PluginDescription& d) { loadPluginInto (selectedStrip, d); }),
      routingPanel (engine),
      setupPanel (engine.deviceManager, midiManager)
{
    juce::addDefaultFormatsToManager (formatManager);

    audioSettingsFile = dataDir.getChildFile ("audio.xml");
    autosaveFile      = dataDir.getChildFile ("ultima-sesion.xml");

    engine.initialiseAudio (audioSettingsFile);
    engine.deviceManager.addChangeListener (this);

    // --- Cabecera ---
    headerName.setFont (juce::Font (juce::FontOptions (24.0f, juce::Font::bold)));
    headerName.setColour (juce::Label::textColourId, juce::Colours::white);
    headerName.setEditable (false, true, false);
    headerName.setMinimumHorizontalScale (0.6f);
    headerName.onTextChange = [this]
    {
        engine.getStrip (selectedStrip).name = headerName.getText().trim();
        engine.touchRouting();
        autosave();
    };
    addAndMakeVisible (headerName);

    for (auto* b : { &previousChannelButton, &nextChannelButton })
    {
        b->setColour (juce::TextButton::buttonColourId, hl::colours::header);
        b->setColour (juce::TextButton::textColourOffId, juce::Colours::white);
        b->setColour (juce::TextButton::buttonOnColourId, hl::colours::accent);
        addAndMakeVisible (*b);
    }
    previousChannelButton.onClick = [this] { selectStrip (selectedStrip - 1); };
    nextChannelButton.onClick = [this] { selectStrip (selectedStrip + 1); };

    headerInfo.setFont (juce::FontOptions (12.0f));
    headerInfo.setColour (juce::Label::textColourId, hl::colours::textDim);
    addAndMakeVisible (headerInfo);

    statusLabel.setFont (juce::FontOptions (11.5f));
    statusLabel.setJustificationType (juce::Justification::centredRight);
    statusLabel.setColour (juce::Label::textColourId, hl::colours::textDim);
    addAndMakeVisible (statusLabel);

    styleTab (overviewTab, "OVERVIEW");
    styleTab (rackTab, "RACK");
    styleTab (showTab, "SHOW");
    styleTab (patchTab, "PATCH");
    styleTab (setupTab, "SETUP");
    overviewTab.onClick = [this] { setPage (Page::overview); };
    rackTab.onClick     = [this] { setPage (Page::rack); };
    showTab.onClick     = [this] { setPage (Page::show); };
    patchTab.onClick   = [this] { setPage (Page::patch); };
    setupTab.onClick   = [this] { setPage (Page::setup); };

    for (auto* b : { &overviewTab, &rackTab, &showTab, &patchTab, &setupTab })
        addAndMakeVisible (*b);

    // --- Capas ---
    layersTitle.setText ("CAPAS", juce::dontSendNotification);
    layersTitle.setFont (juce::Font (juce::FontOptions (11.0f, juce::Font::bold)));
    layersTitle.setColour (juce::Label::textColourId, hl::colours::textDim);
    layersTitle.setJustificationType (juce::Justification::centred);
    addAndMakeVisible (layersTitle);
    addCustomLayerButton.setButtonText ("+ CUSTOM");
    addCustomLayerButton.setColour (juce::TextButton::buttonColourId, hl::colours::header);
    addCustomLayerButton.setColour (juce::TextButton::textColourOffId, hl::colours::text);
    addCustomLayerButton.onClick = [this] { createCustomLayerDialog(); };
    addAndMakeVisible (addCustomLayerButton);

    // --- Paginas ---
    addAndMakeVisible (mixView);
    addAndMakeVisible (libraryPanel);
    addChildComponent (rackView);
    addChildComponent (showView);
    addChildComponent (routingPanel);
    addChildComponent (setupPanel);

    rackTitle.setText ("RACK · CADENA DEL CANAL", juce::dontSendNotification);
    rackTitle.setFont (juce::FontOptions (18.0f, juce::Font::bold));
    rackTitle.setColour (juce::Label::textColourId, juce::Colours::white);
    rackView.addAndMakeVisible (rackTitle);
    rackChainTitle.setText ("PLUGINS INSERTADOS", juce::dontSendNotification);
    rackChainTitle.setColour (juce::Label::textColourId, hl::colours::textDim);
    rackChainTitle.setFont (juce::FontOptions (12.0f));
    rackChainTitle.setJustificationType (juce::Justification::topLeft);
    rackView.addAndMakeVisible (rackChainTitle);

    rackView.addAndMakeVisible (rackEditorHolder);
    rackView.addAndMakeVisible (rackInPanel);
    rackView.addAndMakeVisible (rackOutPanel);

    rackNotice.setJustificationType (juce::Justification::centred);
    rackNotice.setFont (juce::FontOptions (16.0f));
    rackNotice.setColour (juce::Label::textColourId, hl::colours::textDim);
    rackNotice.setVisible (false);
    rackView.addAndMakeVisible (rackNotice);

    rackDetachButton.setButtonText ("VENTANA");
    rackDetachButton.setTooltip (hl::T ("Abre este plugin en una ventana flotante (por ejemplo, para llevarla a una segunda pantalla)"));
    rackDetachButton.setColour (juce::TextButton::buttonColourId, hl::colours::header);
    rackDetachButton.setColour (juce::TextButton::textColourOffId, hl::colours::text);
    rackDetachButton.onClick = [this]
    {
        auto& st = engine.getStrip (selectedStrip);
        const int slot = rackLastSlot[(size_t) selectedStrip];

        if (! juce::isPositiveAndBelow (slot, st.slots.size()))
            return;

        const auto name = st.slots.getUnchecked (slot)->name;
        rackTooBigSlot = -1;
        releaseRackEditor();                      // un plugin solo puede tener una interfaz a la vez
        requestOpenEditor (selectedStrip, slot);
        setRackNotice (hl::T ("«") + name + hl::T ("» está abierto en una ventana flotante.\n\nCiérrala, o elígelo en la lista, para verlo aquí otra vez."));
        layoutRackAll();
    };
    rackView.addAndMakeVisible (rackDetachButton);

    showTitle.setText (hl::T ("SHOW · GESTIÓN DE SESIONES"), juce::dontSendNotification);
    showTitle.setFont (juce::FontOptions (20.0f, juce::Font::bold));
    showTitle.setColour (juce::Label::textColourId, juce::Colours::white);
    showView.addAndMakeVisible (showTitle);
    for (auto* b : { &showNewButton, &showOpenButton, &showSaveButton, &showSaveAsButton })
    {
        b->setColour (juce::TextButton::buttonColourId, hl::colours::header);
        b->setColour (juce::TextButton::textColourOffId, hl::colours::text);
        showView.addAndMakeVisible (*b);
    }
    showNewButton.setButtonText (hl::T ("NUEVA SESIÓN"));
    showOpenButton.setButtonText (hl::T ("ABRIR SESIÓN"));
    showSaveButton.setButtonText ("GUARDAR");
    showSaveAsButton.setButtonText ("GUARDAR COMO");
    showNewButton.onClick = [this] { newSession(); };
    showOpenButton.onClick = [this] { openSessionDialog(); };
    showSaveButton.onClick = [this] { quickSave(); };
    showSaveAsButton.onClick = [this] { saveSessionAs(); };
    sessionHistoryLabel.setColour (juce::Label::textColourId, hl::colours::text);
    sessionHistoryLabel.setJustificationType (juce::Justification::topLeft);
    sessionHistoryLabel.setMinimumHorizontalScale (0.8f);
    showView.addAndMakeVisible (sessionHistoryLabel);
    refreshSessionHistory();

    setupPanel.onNumStrips      = [this] (int n) { requestNumStrips (n); };
    midiManager.setActionHandler ([this] (const juce::String& target, float value) { handleMidiAction (target, value); });
    setupPanel.onRescan         = [this] { library.startScan(); };
    setupPanel.onNewSession     = [this] { newSession(); };
    setupPanel.onOpenSession    = [this] { openSessionDialog(); };
    setupPanel.onSaveSession    = [this] { quickSave(); };
    setupPanel.onSaveSessionAs  = [this] { saveSessionAs(); };

    overviewTab.setToggleState (true, juce::dontSendNotification);

    setSize (1360, 800);

    // Recuperar la ultima sesion si existe (si no, 32 canales vacios).
    if (autosaveFile.existsAsFile())
        loadSessionFrom (autosaveFile);
    else
    {
        rebuildLayerButtons();
        showLayer (0);
    }

    updateSetupInfo();
    library.startScan();
    startTimerHz (30);
}

MainComponent::~MainComponent()
{
    stopTimer();
    engine.deviceManager.removeChangeListener (this);

    if (pending.empty())
        autosave();

    engine.saveAudioSettings (audioSettingsFile);
    releaseRackEditor();
    windows.clear();
    stripComps.clear();
}

//==============================================================================
void MainComponent::paint (juce::Graphics& g)
{
    g.fillAll (hl::colours::background);

    // Cabecera
    g.setColour (hl::colours::panel);
    g.fillRect (0, 0, getWidth(), 54);
    g.setColour (hl::colours::outline);
    g.drawHorizontalLine (53, 0.0f, (float) getWidth());

    // Marca
    g.setColour (hl::colours::accent);
    g.setFont (juce::Font (juce::FontOptions (11.0f, juce::Font::bold)));
    g.drawText ("AVBLiveRack", getWidth() - 116, 1, 110, 13, juce::Justification::centredRight);
}

void MainComponent::resized()
{
    auto r = getLocalBounds();
    auto header = r.removeFromTop (54);

    // Las cinco vistas quedan a la izquierda; el estado ocupa el centro y
    // el canal seleccionado permanece visible arriba a la derecha en todas ellas.
    auto tabs = header.removeFromLeft (5 * 108).reduced (0, 9);
    overviewTab.setBounds (tabs.removeFromLeft (108).reduced (2, 0));
    rackTab.setBounds (tabs.removeFromLeft (108).reduced (2, 0));
    showTab.setBounds (tabs.removeFromLeft (108).reduced (2, 0));
    patchTab.setBounds (tabs.removeFromLeft (108).reduced (2, 0));
    setupTab.setBounds (tabs.removeFromLeft (108).reduced (2, 0));

    auto channelArea = header.removeFromRight (330).reduced (6, 2);
    auto previousArea = channelArea.removeFromLeft (28).reduced (1, 7);
    previousChannelButton.setBounds (previousArea);
    channelArea.removeFromLeft (4);
    auto nextArea = channelArea.removeFromRight (28).reduced (1, 7);
    nextChannelButton.setBounds (nextArea);
    channelArea.removeFromRight (4);
    auto nameArea = channelArea;
    headerName.setBounds (nameArea.removeFromTop (30));
    headerInfo.setBounds (nameArea);

    statusLabel.setBounds (header.reduced (8, 12));

    const bool isOverview = (page == Page::overview);
    auto left = isOverview ? r.removeFromLeft (112) : juce::Rectangle<int>();
    auto right = isOverview ? r.removeFromRight (250) : juce::Rectangle<int>();

    layersTitle.setBounds (left.removeFromTop (28));
    left.removeFromTop (2);

    for (auto& b : layerButtons) b->setBounds (left.removeFromTop (40).reduced (6, 3));
    for (size_t i = 0; i < customLayerButtons.size(); ++i)
    {
        auto row = left.removeFromTop (40).reduced (3, 3);
        auto controls = row.removeFromRight (48);
        customLayerButtons[i]->setBounds (row);
        customLayerUpButtons[i]->setBounds (controls.removeFromLeft (16).reduced (1));
        customLayerDownButtons[i]->setBounds (controls.removeFromLeft (16).reduced (1));
        customLayerDeleteButtons[i]->setBounds (controls.removeFromLeft (16).reduced (1));
    }
    addCustomLayerButton.setBounds (left.removeFromTop (40).reduced (4, 3));

    libraryPanel.setBounds (right);
    mixView.setBounds (r);
    rackView.setBounds (r);
    showView.setBounds (r);
    routingPanel.setBounds (r);
    setupPanel.setBounds (r);

    layoutRackAll();

    showTitle.setBounds (r.getX() + 24, r.getY() + 22, r.getWidth() - 48, 36);
    showNewButton.setBounds (r.getX() + 24, r.getY() + 82, 150, 36);
    showOpenButton.setBounds (r.getX() + 184, r.getY() + 82, 150, 36);
    showSaveButton.setBounds (r.getX() + 344, r.getY() + 82, 130, 36);
    showSaveAsButton.setBounds (r.getX() + 484, r.getY() + 82, 150, 36);
    sessionHistoryLabel.setBounds (r.getX() + 24, r.getY() + 142, juce::jmin (700, r.getWidth() - 48), r.getHeight() - 160);

    layoutStrips();
}

void MainComponent::setPage (Page newPage)
{
    page = newPage;

    mixView.setVisible (page == Page::overview);
    libraryPanel.setVisible (page == Page::overview);
    layersTitle.setVisible (page == Page::overview);
    for (auto& b : layerButtons) b->setVisible (page == Page::overview);
    for (auto& b : customLayerButtons) b->setVisible (page == Page::overview);
    for (auto& b : customLayerUpButtons) b->setVisible (page == Page::overview);
    for (auto& b : customLayerDownButtons) b->setVisible (page == Page::overview);
    for (auto& b : customLayerDeleteButtons) b->setVisible (page == Page::overview);
    addCustomLayerButton.setVisible (page == Page::overview);

    rackView.setVisible (page == Page::rack);
    showView.setVisible (page == Page::show);
    routingPanel.setVisible (page == Page::patch);
    setupPanel.setVisible (page == Page::setup);

    if (page == Page::rack)
    {
        resized();              // el panel RACK debe tener su tamano definitivo antes de decidir si el plugin cabe
        rebuildRackView();
    }

    overviewTab.setToggleState (page == Page::overview, juce::dontSendNotification);
    rackTab.setToggleState (page == Page::rack, juce::dontSendNotification);
    showTab.setToggleState (page == Page::show, juce::dontSendNotification);
    patchTab.setToggleState (page == Page::patch, juce::dontSendNotification);
    setupTab.setToggleState (page == Page::setup, juce::dontSendNotification);
    resized();
}

//==============================================================================
// Capas y canales

void MainComponent::rebuildLayerButtons()
{
    layerButtons.clear();
    for (auto& b : customLayerButtons) removeChildComponent (b.get());
    for (auto& b : customLayerUpButtons) removeChildComponent (b.get());
    for (auto& b : customLayerDownButtons) removeChildComponent (b.get());
    for (auto& b : customLayerDeleteButtons) removeChildComponent (b.get());
    customLayerButtons.clear();
    customLayerUpButtons.clear();
    customLayerDownButtons.clear();
    customLayerDeleteButtons.clear();

    const int n = engine.getNumStrips();
    const int layers = (n + hl::stripsPerLayer - 1) / hl::stripsPerLayer;

    for (int l = 0; l < layers; ++l)
    {
        auto b = std::make_unique<juce::TextButton>();
        const int first = l * hl::stripsPerLayer + 1;
        const int last = juce::jmin (n, (l + 1) * hl::stripsPerLayer);

        b->setButtonText (juce::String (first) + "-" + juce::String (last));
        b->setClickingTogglesState (true);
        b->setRadioGroupId (4712);
        b->setColour (juce::TextButton::buttonColourId, hl::colours::header);
        b->setColour (juce::TextButton::buttonOnColourId, hl::colours::accent);
        b->setColour (juce::TextButton::textColourOffId, hl::colours::text);
        b->setColour (juce::TextButton::textColourOnId, juce::Colours::white);
        b->onClick = [this, l] { showLayer (l); };
        b->setVisible (page == Page::overview);
        addAndMakeVisible (*b);
        layerButtons.push_back (std::move (b));
    }
    for (int i = 0; i < (int) customLayers.size(); ++i)
    {
        auto b = std::make_unique<juce::TextButton> (customLayers[(size_t) i].name);
        b->setClickingTogglesState (true);
        b->setRadioGroupId (4712);
        b->setColour (juce::TextButton::buttonColourId, hl::colours::header);
        b->setColour (juce::TextButton::buttonOnColourId, hl::colours::accent);
        b->setColour (juce::TextButton::textColourOffId, hl::colours::text);
        b->setColour (juce::TextButton::textColourOnId, juce::Colours::white);
        b->onClick = [this, i] { showCustomLayer (i); };
        b->setVisible (page == Page::overview);
        addAndMakeVisible (*b);
        customLayerButtons.push_back (std::move (b));

        auto makeControl = [this] (const juce::String& text, std::function<void()> action)
        {
            auto control = std::make_unique<juce::TextButton> (text);
            control->setColour (juce::TextButton::buttonColourId, hl::colours::header);
            control->setColour (juce::TextButton::textColourOffId, hl::colours::textDim);
            control->onClick = std::move (action);
            control->setVisible (page == Page::overview);
            addAndMakeVisible (*control);
            return control;
        };
        customLayerUpButtons.push_back (makeControl ("^", [this, i] { moveCustomLayer (i, -1); }));
        customLayerDownButtons.push_back (makeControl ("v", [this, i] { moveCustomLayer (i, 1); }));
        customLayerDeleteButtons.push_back (makeControl ("x", [this, i] { deleteCustomLayer (i); }));
    }

    resized();
}

void MainComponent::showLayer (int layer)
{
    const int layers = juce::jmax (1, (int) layerButtons.size());
    currentLayer = juce::jlimit (0, layers - 1, layer);
    currentCustomLayer = -1;

    // Mantener una sola capa iluminada incluso cuando la seleccion cambia
    // desde codigo (por ejemplo, al restaurar una sesion o reducir canales).
    for (int i = 0; i < (int) layerButtons.size(); ++i)
        layerButtons[(size_t) i]->setToggleState (i == currentLayer, juce::dontSendNotification);

    const int first = currentLayer * hl::stripsPerLayer;

    if (selectedStrip < first || selectedStrip >= first + hl::stripsPerLayer || selectedStrip >= engine.getNumStrips())
        selectedStrip = first;

    rebuildStripComponents();
    updateHeader();
}

void MainComponent::rebuildStripComponents()
{
    stripComps.clear();
    std::vector<int> channels;
    if (currentCustomLayer >= 0 && currentCustomLayer < (int) customLayers.size())
        channels = customLayers[(size_t) currentCustomLayer].channels;
    else
    {
        const int first = currentLayer * hl::stripsPerLayer;
        const int last = juce::jmin (engine.getNumStrips(), first + hl::stripsPerLayer);
        for (int i = first; i < last; ++i) channels.push_back (i);
    }
    for (int i : channels)
    {
        if (! juce::isPositiveAndBelow (i, engine.getNumStrips())) continue;
        auto c = std::make_unique<ChannelStripComponent> (engine, *this, i);
        c->setSelected (i == selectedStrip);
        mixView.addAndMakeVisible (*c);
        stripComps.push_back (std::move (c));
    }

    layoutStrips();
}

void MainComponent::layoutStrips()
{
    // Las capas CUSTOM conservan siempre una rejilla de 16 posiciones.
    // Los canales asignados ocupan las primeras posiciones y el espacio
    // restante queda vacio, sin ensanchar los strips existentes.
    const int columns = (currentCustomLayer >= 0 && currentCustomLayer < (int) customLayers.size())
        ? hl::stripsPerLayer
        : juce::jmax (1, (int) stripComps.size());

    const int w = mixView.getWidth() / columns;
    int x = 0;

    for (auto& c : stripComps)
    {
        c->setBounds (x, 0, w, mixView.getHeight());
        x += w;
    }
}

void MainComponent::selectStrip (int stripIndex)
{
    selectedStrip = juce::jlimit (0, engine.getNumStrips() - 1, stripIndex);

    // La navegación con las flechas es global. Si el canal siguiente no
    // pertenece a la capa visible, cambiamos al banco estándar correspondiente.
    bool visibleInCurrentLayer = false;
    if (currentCustomLayer >= 0 && currentCustomLayer < (int) customLayers.size())
    {
        const auto& channels = customLayers[(size_t) currentCustomLayer].channels;
        visibleInCurrentLayer = std::find (channels.begin(), channels.end(), selectedStrip) != channels.end();
    }
    else
    {
        const int first = currentLayer * hl::stripsPerLayer;
        visibleInCurrentLayer = selectedStrip >= first
                             && selectedStrip < juce::jmin (engine.getNumStrips(), first + hl::stripsPerLayer);
    }

    if (! visibleInCurrentLayer && page == Page::overview)
    {
        showLayer (selectedStrip / hl::stripsPerLayer);
        return;
    }

    for (auto& c : stripComps)
        c->setSelected (c->getIndex() == selectedStrip);

    updateHeader();
    if (page == Page::rack) rebuildRackView();
}

void MainComponent::updateHeader()
{
    const auto& st = engine.getStrip (selectedStrip);

    if (! headerName.isBeingEdited() && headerName.getText() != st.name)
        headerName.setText (st.name, juce::dontSendNotification);

    headerInfo.setText (hl::T ("Canal ") + juce::String (selectedStrip + 1) + hl::T ("  ·  ")
                            + juce::String (st.slots.size()) + hl::T (" plugins")
                            + (st.numChannels.load() == 2 ? hl::T ("  ·  estéreo") : hl::T ("  ·  mono")),
                        juce::dontSendNotification);

    previousChannelButton.setEnabled (selectedStrip > 0);
    nextChannelButton.setEnabled (selectedStrip < engine.getNumStrips() - 1);
}

void MainComponent::updateStatus()
{
    juce::String text;

    if (! pending.empty())
        text = hl::T ("Cargando plugins ") + juce::String (totalPending - (int) pending.size()) + "/" + juce::String (totalPending) + "...";
    else if (library.isScanning())
        text = hl::T ("Buscando plugins: ") + library.getStatus();
    else
    {
        if (auto* device = engine.deviceManager.getCurrentAudioDevice())
        {
            text = "CPU " + juce::String (juce::roundToInt (engine.deviceManager.getCpuUsage() * 100.0)) + "%   "
                   + juce::String (device->getCurrentSampleRate() / 1000.0, 1) + " kHz   buf "
                   + juce::String (device->getCurrentBufferSizeSamples())
                   + "   IN " + juce::String (engine.getNumDeviceInputs())
                   + " / OUT " + juce::String (engine.getNumDeviceOutputs());
        }
        else
        {
            text = hl::T ("Sin dispositivo de audio (SETUP)");
        }
    }

    if (statusLabel.getText() != text)
        statusLabel.setText (text, juce::dontSendNotification);
}

void MainComponent::updateSetupInfo()
{
    setupPanel.setInfo (currentSessionFile.getFileName(), engine.getNumStrips());
}

void MainComponent::timerCallback()
{
    ++tick;

    // Los medidores se "consumen" al leerse: solo los lee quien esta a la vista.
    if (page == Page::rack)
    {
        rackInPanel.updateMeters();
        rackOutPanel.updateMeters();
    }
    else
    {
        for (auto& c : stripComps)
            c->updateMeters();
    }

    if (tick % 6 == 0)
    {
        for (auto& c : stripComps)
            c->refreshState();

        if (page == Page::rack)
        {
            rackInPanel.refresh();
            rackOutPanel.refresh();
        }

        updateHeader();
        updateStatus();
    }

    if (tick % (30 * 60) == 0 && pending.empty())
        autosave();
}

void MainComponent::changeListenerCallback (juce::ChangeBroadcaster*)
{
    engine.saveAudioSettings (audioSettingsFile);
    updateStatus();
}

//==============================================================================
// Numero de canales

void MainComponent::requestNumStrips (int newCount)
{
    newCount = juce::jlimit (1, hl::maxStrips, newCount);
    const int current = engine.getNumStrips();

    if (newCount >= current)
    {
        doSetNumStrips (newCount);
        return;
    }

    int withPlugins = 0;

    for (int s = newCount; s < current; ++s)
        withPlugins += engine.getStrip (s).slots.size();

    if (withPlugins == 0)
    {
        doSetNumStrips (newCount);
        return;
    }

    juce::Component::SafePointer<MainComponent> safe (this);

    auto options = juce::MessageBoxOptions::makeOptionsOkCancel (
        juce::MessageBoxIconType::WarningIcon,
        hl::T ("Quitar canales"),
        hl::T ("Los canales ") + juce::String (newCount + 1) + "-" + juce::String (current)
            + hl::T (" tienen ") + juce::String (withPlugins) + hl::T (" plugins cargados que se perderán. ¿Continuar?"),
        hl::T ("Quitar"), hl::T ("Cancelar"));

    juce::AlertWindow::showAsync (options, [safe, newCount] (int result)
    {
        if (result == 1 && safe != nullptr)
            safe->doSetNumStrips (newCount);
    });
}

void MainComponent::doSetNumStrips (int newCount)
{
    for (int s = newCount; s < engine.getNumStrips(); ++s)
        closeWindowsOfStrip (s);

    engine.setNumStrips (newCount);
    rebuildLayerButtons();
    showLayer (juce::jmin (currentLayer, (engine.getNumStrips() - 1) / hl::stripsPerLayer));
    updateSetupInfo();
}

//==============================================================================
// Plugins

void MainComponent::requestAddPlugin (int stripIndex, juce::Component* anchor)
{
    juce::Component::SafePointer<MainComponent> safe (this);

    auto panel = std::make_unique<PluginLibraryPanel> (library,
        [safe, stripIndex] (const juce::PluginDescription& d)
        {
            if (safe != nullptr)
                safe->loadPluginInto (stripIndex, d);
        });

    panel->setSize (380, 460);
    juce::CallOutBox::launchAsynchronously (std::move (panel), anchor->getScreenBounds(), nullptr);
}

void MainComponent::requestDropPlugin (int stripIndex, const juce::String& pluginIdentifier)
{
    if (auto desc = library.getList().getTypeForIdentifierString (pluginIdentifier))
    {
        selectStrip (stripIndex);
        loadPluginInto (stripIndex, *desc);
    }
}

void MainComponent::requestSelect (int stripIndex)
{
    if (stripIndex != selectedStrip)
        selectStrip (stripIndex);
}

void MainComponent::loadPluginInto (int stripIndex, const juce::PluginDescription& description)
{
    juce::Component::SafePointer<MainComponent> safe (this);

    formatManager.createPluginInstanceAsync (description,
                                             engine.getSampleRate(),
                                             engine.getBlockSize(),
                                             [safe, stripIndex] (std::unique_ptr<juce::AudioPluginInstance> instance,
                                                                 const juce::String& error)
                                             {
                                                 if (safe == nullptr)
                                                     return;

                                                 juce::String problem = error;

                                                 if (instance != nullptr
                                                      && stripIndex < safe->engine.getNumStrips()
                                                      && safe->engine.addPlugin (stripIndex, std::move (instance), problem))
                                                 {
                                                     for (auto& c : safe->stripComps)
                                                         c->refreshState();

                                                     safe->updateHeader();
                                                     return;
                                                 }

                                                 juce::AlertWindow::showMessageBoxAsync (
                                                     juce::MessageBoxIconType::WarningIcon,
                                                     hl::T ("No se pudo cargar el plugin"),
                                                     problem);
                                             });
}

void MainComponent::requestOpenEditor (int stripIndex, int slotIndex)
{
    if (! juce::isPositiveAndBelow (stripIndex, engine.getNumStrips()))
        return;

    auto& st = engine.getStrip (stripIndex);
    if (! juce::isPositiveAndBelow (slotIndex, st.slots.size()))
        return;

    auto* plugin = st.slots.getUnchecked (slotIndex)->plugin.get();
    if (plugin == nullptr || ! plugin->hasEditor())
        return;

    // Si la ventana de este plugin ya existe, reutilizarla en lugar de crear
    // un segundo editor para la misma instancia.
    for (auto& window : windows)
    {
        if (window != nullptr && window->plugin == plugin)
        {
            window->setVisible (true);
            window->toFront (true);
            return;
        }
    }

    // Un plugin solo puede tener UNA interfaz a la vez: si esta abierta en RACK, se suelta antes.
    if (rackEditorPlugin == plugin)
        releaseRackEditor();

    auto* editor = plugin->createEditorIfNeeded();
    if (editor == nullptr)
        return;

    if (stripIndex != selectedStrip)
        selectStrip (stripIndex);

    juce::Component::SafePointer<MainComponent> safe (this);
    auto window = std::make_unique<PluginWindow> (
        plugin->getName(), *plugin, editor,
        [safe, plugin]
        {
            if (safe != nullptr)
                safe->closeWindowLater (plugin);
        });

    // Las ventanas flotantes pueden ampliarse independientemente del espacio
    // reservado al editor dentro de la pestaña RACK.
    window->setResizable (true, true);
    window->setVisible (true);
    window->toFront (true);
    windows.push_back (std::move (window));
}

void MainComponent::requestRemovePlugin (int stripIndex, int slotIndex)
{
    auto& st = engine.getStrip (stripIndex);

    if (! juce::isPositiveAndBelow (slotIndex, st.slots.size()))
        return;

    rackKnownSize.erase (st.slots.getUnchecked (slotIndex)->plugin.get());

    if (rackEditorPlugin == st.slots.getUnchecked (slotIndex)->plugin.get())
        releaseRackEditor();

    closeWindowNow (st.slots.getUnchecked (slotIndex)->plugin.get());
    auto removed = engine.removePlugin (stripIndex, slotIndex);   // se destruye al salir
    juce::ignoreUnused (removed);

    if (page == Page::rack)
    {
        rackLastSlot[(size_t) stripIndex] = 0;
        rebuildRackView();
    }

    for (auto& c : stripComps)
        c->refreshState();

    updateHeader();
}

void MainComponent::closeWindowNow (juce::AudioPluginInstance* plugin)
{
    windows.erase (std::remove_if (windows.begin(), windows.end(),
                                   [plugin] (const std::unique_ptr<PluginWindow>& w)
                                   {
                                       return w->plugin == plugin;
                                   }),
                   windows.end());
}

void MainComponent::closeWindowLater (juce::AudioPluginInstance* plugin)
{
    // La ventana no puede destruirse a si misma desde su propio boton de cerrar:
    // se difiere al siguiente ciclo del bucle de mensajes.
    juce::Component::SafePointer<MainComponent> safe (this);

    juce::MessageManager::callAsync ([safe, plugin]
                                     {
                                         if (safe != nullptr)
                                             safe->closeWindowNow (plugin);
                                     });
}

void MainComponent::closeWindowsOfStrip (int stripIndex)
{
    std::vector<juce::AudioPluginInstance*> plugins;

    for (auto* slot : engine.getStrip (stripIndex).slots)
        plugins.push_back (slot->plugin.get());

    for (auto* p : plugins)
        closeWindowNow (p);
}

//==============================================================================
// Sesiones

std::unique_ptr<juce::XmlElement> MainComponent::createSessionXml()
{
    auto root = std::make_unique<juce::XmlElement> ("SESION");
    root->setAttribute ("version", 1);
    root->addChildElement (engine.createStripsXml().release());
    midiManager.saveToXml (*root);
    saveCustomLayersToXml (*root);
    return root;
}

void MainComponent::saveSessionTo (const juce::File& file)
{
    if (auto xml = createSessionXml())
        if (! xml->writeTo (file))
            juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon,
                                                    hl::T ("No se pudo guardar"),
                                                    hl::T ("No se pudo escribir el archivo:\n") + file.getFullPathName());
}

void MainComponent::autosave()
{
    if (autosaveFile.existsAsFile())
        autosaveFile.copyFileTo (autosaveFile.withFileExtension (".bak"));

    if (auto xml = createSessionXml())
        xml->writeTo (autosaveFile);
}

void MainComponent::quickSave()
{
    if (currentSessionFile != juce::File())
    {
        saveSessionTo (currentSessionFile);
        autosave();
    }
    else
    {
        saveSessionAs();
    }
}

void MainComponent::saveSessionAs()
{
    chooser = std::make_unique<juce::FileChooser> (hl::T ("Guardar sesión"),
                                                   currentSessionFile != juce::File() ? currentSessionFile
                                                                                      : juce::File::getSpecialLocation (juce::File::userDocumentsDirectory)
                                                                                            .getChildFile ("Sesion.avbrack"),
                                                   "*.avbrack");

    juce::Component::SafePointer<MainComponent> safe (this);

    chooser->launchAsync (juce::FileBrowserComponent::saveMode
                              | juce::FileBrowserComponent::canSelectFiles
                              | juce::FileBrowserComponent::warnAboutOverwriting,
                          [safe] (const juce::FileChooser& fc)
                          {
                              auto file = fc.getResult();

                              if (safe == nullptr || file == juce::File())
                                  return;

                              if (file.getFileExtension().isEmpty())
                                  file = file.withFileExtension (".avbrack");

                              safe->currentSessionFile = file;
                              safe->addSessionToHistory (file);
                              safe->saveSessionTo (file);
                              safe->autosave();
                              safe->updateSetupInfo();
                          });
}

void MainComponent::openSessionDialog()
{
    chooser = std::make_unique<juce::FileChooser> (hl::T ("Abrir sesión"),
                                                   currentSessionFile != juce::File() ? currentSessionFile
                                                                                      : juce::File::getSpecialLocation (juce::File::userDocumentsDirectory),
                                                   "*.avbrack");

    juce::Component::SafePointer<MainComponent> safe (this);

    chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                          [safe] (const juce::FileChooser& fc)
                          {
                              const auto file = fc.getResult();

                              if (safe == nullptr || ! file.existsAsFile())
                                  return;

                              safe->loadSessionFrom (file);
                              safe->currentSessionFile = file;
                              safe->addSessionToHistory (file);
                              safe->updateSetupInfo();
                          });
}

void MainComponent::loadSessionFrom (const juce::File& file)
{
    auto xml = juce::XmlDocument::parse (file);

    if (xml == nullptr || xml->getTagName() != "SESION")
    {
        juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon,
                                                hl::T ("No se pudo abrir"),
                                                hl::T ("El archivo no es una sesión válida de AVBLiveRack:\n") + file.getFullPathName());
        rebuildLayerButtons();
        showLayer (0);
        return;
    }

    applySessionXml (*xml);
}

void MainComponent::applySessionXml (const juce::XmlElement& root)
{
    pending.clear();
    failedPlugins.clear();
    rackKnownSize.clear();
    releaseRackEditor();
    windows.clear();      // primero se cierran los editores...

    restoreCustomLayersFromXml (root);
    midiManager.restoreFromXml (root);
    auto* strips = root.getChildByName ("CANALES");
    const int n = strips != nullptr ? juce::jlimit (1, hl::maxStrips, strips->getNumChildElements()) : 32;

    engine.resetAll (n);  // ...y despues se destruyen los plugins

    if (strips != nullptr)
    {
        int s = 0;

        for (auto* e : strips->getChildWithTagNameIterator ("CANAL"))
        {
            if (s >= n)
                break;

            engine.restoreStripSettings (s, *e);

            for (auto* slotXml : e->getChildWithTagNameIterator ("SLOT"))
                pending.push_back ({ s, std::make_unique<juce::XmlElement> (*slotXml) });

            ++s;
        }
    }

    totalPending = (int) pending.size();
    selectedStrip = 0;
    currentLayer = 0;
    rebuildLayerButtons();
    showLayer (0);
    updateSetupInfo();
    loadNextPending();
}

void MainComponent::newSession()
{
    juce::Component::SafePointer<MainComponent> safe (this);

    auto options = juce::MessageBoxOptions::makeOptionsOkCancel (
        juce::MessageBoxIconType::QuestionIcon,
        hl::T ("Nueva sesión"),
        hl::T ("Se cerrará la sesión actual y se quitarán todos los plugins. ¿Continuar?"),
        hl::T ("Continuar"), hl::T ("Cancelar"));

    juce::AlertWindow::showAsync (options, [safe] (int result)
    {
        if (result != 1 || safe == nullptr)
            return;

        juce::XmlElement empty ("SESION");
        safe->currentSessionFile = juce::File();
        safe->applySessionXml (empty);
    });
}

void MainComponent::loadNextPending()
{
    if (pending.empty())
    {
        if (failedPlugins.size() > 0)
        {
            juce::AlertWindow::showMessageBoxAsync (
                juce::MessageBoxIconType::WarningIcon,
                hl::T ("Algunos plugins no se pudieron cargar"),
                failedPlugins.joinIntoString ("\n"));
            failedPlugins.clear();
        }

        for (auto& c : stripComps)
            c->refreshState();

        updateHeader();
        return;
    }

    auto item = std::move (pending.front());
    pending.pop_front();

    juce::PluginDescription description;
    auto* descriptionXml = item.xml->getChildByName ("PLUGIN");

    if (descriptionXml == nullptr || ! description.loadFromXml (*descriptionXml))
    {
        failedPlugins.add (hl::T ("(plugin desconocido en el canal ") + juce::String (item.strip + 1) + ")");
        juce::Component::SafePointer<MainComponent> safe (this);
        juce::MessageManager::callAsync ([safe] { if (safe != nullptr) safe->loadNextPending(); });
        return;
    }

    const bool bypass = item.xml->getBoolAttribute ("bypass", false);
    const auto state = item.xml->getStringAttribute ("estado");
    const int stripIndex = item.strip;

    juce::Component::SafePointer<MainComponent> safe (this);

    formatManager.createPluginInstanceAsync (description, engine.getSampleRate(), engine.getBlockSize(),
        [safe, stripIndex, bypass, state, description] (std::unique_ptr<juce::AudioPluginInstance> instance,
                                                        const juce::String& error)
        {
            if (safe == nullptr)
                return;

            const auto where = hl::T (" (canal ") + juce::String (stripIndex + 1) + ")";

            if (instance == nullptr)
            {
                safe->failedPlugins.add (description.name + where + ": " + error);
            }
            else
            {
                juce::MemoryBlock block;

                if (block.fromBase64Encoding (state) && block.getSize() > 0)
                    instance->setStateInformation (block.getData(), (int) block.getSize());

                juce::String problem;

                if (safe->engine.addPlugin (stripIndex, std::move (instance), problem))
                {
                    auto& st = safe->engine.getStrip (stripIndex);
                    safe->engine.setBypassed (stripIndex, st.slots.size() - 1, bypass);
                }
                else
                {
                    safe->failedPlugins.add (description.name + where + ": " + problem);
                }
            }

            juce::MessageManager::callAsync ([safe] { if (safe != nullptr) safe->loadNextPending(); });
        });
}


bool MainComponent::hasFloatingWindow (juce::AudioPluginInstance* plugin) const
{
    for (auto& w : windows)
        if (w != nullptr && w->plugin == plugin)
            return true;

    return false;
}

void MainComponent::releaseRackEditor()
{
    if (rackEditor != nullptr)
    {
        rackEditor->removeComponentListener (this);
        rackEditorHolder.removeChildComponent (rackEditor.get());
    }

    rackEditor.reset();
    rackEditorPlugin = nullptr;
    rackEditorSlot = -1;
    rackEditorNativeW = rackEditorNativeH = 0;
}

void MainComponent::setRackNotice (const juce::String& text)
{
    rackNotice.setText (text, juce::dontSendNotification);
    rackNotice.setVisible (true);
}

void MainComponent::clearRackNotice()
{
    rackNotice.setVisible (false);
}

MainComponent::RackAreas MainComponent::computeRackAreas (bool compact) const
{
    RackAreas a;
    auto rr = rackView.getLocalBounds().reduced (compact ? 4 : 6, compact ? 2 : 4);

    auto top = rr.removeFromTop (compact ? 28 : 30);
    a.detach = top.removeFromRight (104);
    top.removeFromRight (6);
    rr.removeFromTop (compact ? 2 : 4);

    const int panelW = compact ? 132 : 150;
    a.inPanel = rr.removeFromLeft (panelW);
    rr.removeFromLeft (compact ? 4 : 6);
    a.outPanel = rr.removeFromRight (panelW);
    rr.removeFromRight (compact ? 4 : 6);

    if (compact)
    {
        // Compacto: los plugins pasan a una fila de botones arriba, en la misma fila que el titulo.
        a.title = top.removeFromLeft (juce::jmin (230, top.getWidth() / 3));
        top.removeFromLeft (6);
        a.list = top;
    }
    else
    {
        a.title = top;
        a.list = rr.removeFromLeft (214);
        rr.removeFromLeft (8);
    }

    a.editor = rr;
    return a;
}

bool MainComponent::fitRackLayoutFor (int w, int h)
{
    const auto normal = computeRackAreas (false).editor;

    if (w <= normal.getWidth() && h <= normal.getHeight())
    {
        rackCompact = false;
        return true;
    }

    const auto compact = computeRackAreas (true).editor;

    if (w <= compact.getWidth() && h <= compact.getHeight())
    {
        rackCompact = true;
        return true;
    }

    return false;
}

void MainComponent::showRackTooBig (const juce::String& pluginName, int w, int h)
{
    releaseRackEditor();
    rackCompact = false;
    rackTooBigSlot = rackLastSlot[(size_t) selectedStrip];
    rackTooBigW = w;
    rackTooBigH = h;
    const auto area = computeRackAreas (true).editor;

    setRackNotice (hl::T ("«") + pluginName + hl::T ("» tiene una interfaz de ") + juce::String (w) + " x " + juce::String (h)
                   + hl::T (" píxeles y en esta ventana solo hay sitio para ") + juce::String (area.getWidth()) + " x "
                   + juce::String (area.getHeight()) + ".\n\n"
                   + hl::T ("Pulsa VENTANA para abrirlo aparte (la ventana se puede llevar a otra pantalla),\no agranda esta ventana."));
}

void MainComponent::layoutRackAll()
{
    if (rackView.getWidth() <= 0 || rackView.getHeight() <= 0)
        return;

    // Si un plugin no cupo antes y ahora si (se ha agrandado la ventana), se muestra solo.
    if (rackEditor == nullptr && rackTooBigSlot >= 0 && page == Page::rack && fitRackLayoutFor (rackTooBigW, rackTooBigH))
    {
        const int slot = rackTooBigSlot;
        rackTooBigSlot = -1;
        showRackPlugin (slot);
        return;
    }

    // Si hay un editor de tamano fijo y ya no cabe (se ha reducido la ventana), se retira con un aviso.
    if (rackEditor != nullptr && rackEditorPlugin != nullptr
         && ! fitRackLayoutFor (rackEditorNativeW, rackEditorNativeH))
        showRackTooBig (rackEditorPlugin->getName(), rackEditorNativeW, rackEditorNativeH);

    const auto a = computeRackAreas (rackCompact);

    rackTitle.setBounds (a.title);
    rackDetachButton.setBounds (a.detach);
    rackInPanel.setBounds (a.inPanel);
    rackOutPanel.setBounds (a.outPanel);

    auto list = a.list;

    if (rackCompact)
    {
        rackChainTitle.setVisible (false);
        const int n = (int) rackPluginButtons.size();
        const int w = n > 0 ? juce::jlimit (60, 170, list.getWidth() / n - 4) : 0;

        for (auto& b : rackPluginButtons)
        {
            b->setBounds (list.removeFromLeft (w));
            list.removeFromLeft (4);
        }
    }
    else
    {
        rackChainTitle.setVisible (true);
        rackChainTitle.setBounds (list.removeFromTop (44));
        list.removeFromTop (4);

        for (auto& b : rackPluginButtons)
        {
            b->setBounds (list.removeFromTop (34));
            list.removeFromTop (4);
        }
    }

    rackEditorHolder.setBounds (a.editor);
    rackNotice.setBounds (a.editor.reduced (40));
    layoutRackEditor();
}

void MainComponent::layoutRackEditor()
{
    if (rackEditor == nullptr)
        return;

    // Nunca se le pide un tamano al plugin: muchos imponen un minimo o una proporcion propios
    // y acaban mas grandes que lo pedido (y se salen del hueco). Se usa el tamano con el que se abrio.
    const int w = rackEditorHolder.getWidth();
    const int h = rackEditorHolder.getHeight();
    rackEditor->setBounds (juce::jmax (0, (w - rackEditorNativeW) / 2), juce::jmax (0, (h - rackEditorNativeH) / 2),
                           rackEditorNativeW, rackEditorNativeH);
}

void MainComponent::componentMovedOrResized (juce::Component& component, bool, bool wasResized)
{
    // El plugin ha cambiado de tamano por su cuenta (p. ej. el usuario tira de su esquina).
    if (! wasResized || rackEditor == nullptr || &component != rackEditor.get() || rackEditorPlugin == nullptr)
        return;

    const int w = component.getWidth(), h = component.getHeight();

    if (w == rackEditorNativeW && h == rackEditorNativeH)
        return;

    rackEditorNativeW = juce::jmax (1, w);
    rackEditorNativeH = juce::jmax (1, h);
    rackKnownSize[rackEditorPlugin] = { rackEditorNativeW, rackEditorNativeH, rackEditor->isResizable() };

    // No se re-maqueta aqui dentro: el editor podria destruirse en mitad de su propio aviso.
    juce::Component::SafePointer<MainComponent> safe (this);
    juce::MessageManager::callAsync ([safe] { if (safe != nullptr) safe->layoutRackAll(); });
}

void MainComponent::rebuildRackView()
{
    releaseRackEditor();
    rackCompact = false;
    rackTooBigSlot = -1;
    clearRackNotice();

    for (auto& b : rackPluginButtons)
        rackView.removeChildComponent (b.get());
    rackPluginButtons.clear();

    auto& st = engine.getStrip (selectedStrip);
    rackTitle.setText (hl::T ("RACK · CANAL ") + juce::String (selectedStrip + 1) + hl::T (" · ") + st.name,
                       juce::dontSendNotification);

    rackInPanel.setStrip (selectedStrip);
    rackOutPanel.setStrip (selectedStrip);

    for (int i = 0; i < st.slots.size(); ++i)
    {
        auto button = std::make_unique<juce::TextButton> (juce::String (i + 1) + ". " + st.slots.getUnchecked (i)->name);
        button->setColour (juce::TextButton::buttonColourId, hl::colours::header);
        button->setColour (juce::TextButton::buttonOnColourId, hl::colours::accent);
        button->setColour (juce::TextButton::textColourOffId, hl::colours::text);
        button->setColour (juce::TextButton::textColourOnId, juce::Colours::white);
        button->onClick = [this, i] { showRackPlugin (i); };
        rackView.addAndMakeVisible (*button);
        rackPluginButtons.push_back (std::move (button));
    }

    if (st.slots.isEmpty())
    {
        rackChainTitle.setText (hl::T ("SIN PLUGINS EN ESTE CANAL"), juce::dontSendNotification);
        setRackNotice (hl::T ("Este canal no tiene plugins.\n\nAñádelos desde OVERVIEW (clic en una casilla vacía o arrastrando desde la biblioteca)."));
    }
    else
    {
        rackChainTitle.setText (hl::T ("CADENA DEL CANAL"), juce::dontSendNotification);
    }

    layoutRackAll();

    // Muestra directamente el ultimo plugin que se vio en este canal (o el primero),
    // salvo que ya este abierto en una ventana flotante.
    if (! st.slots.isEmpty())
    {
        const int slot = juce::jlimit (0, st.slots.size() - 1, rackLastSlot[(size_t) selectedStrip]);

        if (! hasFloatingWindow (st.slots.getUnchecked (slot)->plugin.get()))
            showRackPlugin (slot);
    }
}

void MainComponent::showRackPlugin (int slotIndex)
{
    auto& st = engine.getStrip (selectedStrip);
    if (! juce::isPositiveAndBelow (slotIndex, st.slots.size()))
        return;

    auto* plugin = st.slots.getUnchecked (slotIndex)->plugin.get();

    // Un plugin solo puede tener UNA interfaz a la vez: si esta en una ventana flotante, se cierra.
    closeWindowNow (plugin);
    releaseRackEditor();
    rackCompact = false;
    rackTooBigSlot = -1;
    clearRackNotice();

    rackLastSlot[(size_t) selectedStrip] = slotIndex;

    for (size_t i = 0; i < rackPluginButtons.size(); ++i)
        rackPluginButtons[i]->setToggleState ((int) i == slotIndex, juce::dontSendNotification);

    if (! plugin->hasEditor())
    {
        setRackNotice (plugin->getName() + hl::T (" no tiene interfaz gráfica."));
        layoutRackAll();
        return;
    }

    // Si ya se sabe de otras veces que no cabe, ni siquiera se crea su interfaz.
    const auto known = rackKnownSize.find (plugin);

    if (known != rackKnownSize.end() && ! fitRackLayoutFor (known->second.w, known->second.h))
    {
        showRackTooBig (plugin->getName(), known->second.w, known->second.h);
        layoutRackAll();
        return;
    }

    auto* editor = plugin->createEditorIfNeeded();

    if (editor == nullptr)
    {
        setRackNotice (hl::T ("No se pudo crear la interfaz de ") + plugin->getName());
        layoutRackAll();
        return;
    }

    rackEditor.reset (editor);
    rackEditorPlugin = plugin;
    rackEditorSlot = slotIndex;
    rackEditorNativeW = juce::jmax (1, rackEditor->getWidth());
    rackEditorNativeH = juce::jmax (1, rackEditor->getHeight());
    rackKnownSize[plugin] = { rackEditorNativeW, rackEditorNativeH, rackEditor->isResizable() };

    if (! fitRackLayoutFor (rackEditorNativeW, rackEditorNativeH))
    {
        const auto name = plugin->getName();
        const int w = rackEditorNativeW, h = rackEditorNativeH;
        showRackTooBig (name, w, h);                // libera el editor y avisa
        layoutRackAll();
        return;
    }

    rackEditorHolder.addAndMakeVisible (*rackEditor);
    rackEditor->addComponentListener (this);
    layoutRackAll();
}

void MainComponent::addSessionToHistory (const juce::File& file)
{
    if (file == juce::File())
        return;

    sessionHistory.removeString (file.getFullPathName());
    sessionHistory.insert (0, file.getFullPathName());
    while (sessionHistory.size() > 10)
        sessionHistory.remove (sessionHistory.size() - 1);
    refreshSessionHistory();
}

void MainComponent::refreshSessionHistory()
{
    juce::String text = "HISTORIAL RECIENTE\n";
    if (sessionHistory.isEmpty())
        text += hl::T ("Todavía no hay sesiones guardadas o abiertas.");
    else
        for (int i = 0; i < sessionHistory.size(); ++i)
            text += juce::String (i + 1) + ". " + juce::File (sessionHistory[i]).getFileName() + "\n"
                    + "   " + sessionHistory[i] + "\n";
    sessionHistoryLabel.setText (text, juce::dontSendNotification);
}


void MainComponent::showCustomLayer (int index)
{
    if (! juce::isPositiveAndBelow (index, (int) customLayers.size())) return;
    currentCustomLayer = index;
    for (auto& b : layerButtons) b->setToggleState (false, juce::dontSendNotification);
    for (int i = 0; i < (int) customLayerButtons.size(); ++i)
        customLayerButtons[(size_t) i]->setToggleState (i == index, juce::dontSendNotification);
    if (! customLayers[(size_t) index].channels.empty())
        selectedStrip = customLayers[(size_t) index].channels.front();
    rebuildStripComponents(); updateHeader();
}

void MainComponent::createCustomLayerDialog()
{
    auto* w = new juce::AlertWindow ("Crear Custom Layer",
        "Indica el nombre y los canales separados por comas. Ejemplo: 1, 5, 12, 20",
        juce::MessageBoxIconType::NoIcon);
    w->addTextEditor ("name", "Mi capa", "Nombre");
    w->addTextEditor ("channels", "", "Canales");
    w->addButton ("CREAR", 1); w->addButton ("CANCELAR", 0);
    w->enterModalState (true, juce::ModalCallbackFunction::create ([safe = juce::Component::SafePointer<MainComponent> (this), w] (int result)
    {
        if (safe == nullptr) { delete w; return; }
        if (result == 1)
        {
            CustomLayer layer;
            layer.name = w->getTextEditorContents ("name").trim();
            if (layer.name.isEmpty()) layer.name = "Custom " + juce::String (safe->customLayers.size() + 1);
            juce::StringArray values;
            values.addTokens (w->getTextEditorContents ("channels"), ",; ", "");
            for (auto value : values)
            {
                int ch = value.getIntValue() - 1;
                if (juce::isPositiveAndBelow (ch, safe->engine.getNumStrips())
                    && std::find (layer.channels.begin(), layer.channels.end(), ch) == layer.channels.end())
                    layer.channels.push_back (ch);
            }
            if (! layer.channels.empty())
            {
                safe->customLayers.push_back (std::move (layer));
                safe->rebuildLayerButtons();
                safe->showCustomLayer ((int) safe->customLayers.size() - 1);
                safe->autosave();
            }
            else juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon,
                                                          "Custom Layer", "No hay canales válidos.");
        }
        delete w;
    }));
}

void MainComponent::moveCustomLayer (int index, int offset)
{
    const int target = index + offset;
    if (! juce::isPositiveAndBelow (index, (int) customLayers.size())
        || ! juce::isPositiveAndBelow (target, (int) customLayers.size()))
        return;

    std::swap (customLayers[(size_t) index], customLayers[(size_t) target]);
    if (currentCustomLayer == index) currentCustomLayer = target;
    else if (currentCustomLayer == target) currentCustomLayer = index;

    rebuildLayerButtons();
    if (currentCustomLayer >= 0) showCustomLayer (currentCustomLayer);
    autosave();
}

void MainComponent::deleteCustomLayer (int index)
{
    if (! juce::isPositiveAndBelow (index, (int) customLayers.size())) return;

    auto* w = new juce::AlertWindow ("Eliminar Custom Layer",
                                     "¿Quieres eliminar la capa personalizada '" + customLayers[(size_t) index].name + "'?",
                                     juce::MessageBoxIconType::WarningIcon);
    w->addButton ("ELIMINAR", 1);
    w->addButton ("CANCELAR", 0);
    w->enterModalState (true, juce::ModalCallbackFunction::create ([safe = juce::Component::SafePointer<MainComponent> (this), w, index] (int result)
    {
        if (safe == nullptr) { delete w; return; }
        if (result == 1 && juce::isPositiveAndBelow (index, (int) safe->customLayers.size()))
        {
            safe->customLayers.erase (safe->customLayers.begin() + index);
            if (safe->currentCustomLayer == index) safe->currentCustomLayer = -1;
            else if (safe->currentCustomLayer > index) --safe->currentCustomLayer;
            safe->rebuildLayerButtons();
            if (safe->currentCustomLayer >= 0) safe->showCustomLayer (safe->currentCustomLayer);
            else safe->showLayer (safe->currentLayer);
            safe->autosave();
        }
        delete w;
    }));
}

void MainComponent::saveCustomLayersToXml (juce::XmlElement& root) const
{
    auto* parent = root.createNewChildElement ("CUSTOM_LAYERS");
    for (const auto& layer : customLayers)
    {
        auto* e = parent->createNewChildElement ("LAYER");
        e->setAttribute ("name", layer.name);
        juce::String ids;
        for (int ch : layer.channels) { if (ids.isNotEmpty()) ids << ","; ids << (ch + 1); }
        e->setAttribute ("channels", ids);
    }
}

void MainComponent::restoreCustomLayersFromXml (const juce::XmlElement& root)
{
    customLayers.clear();
    if (auto* parent = root.getChildByName ("CUSTOM_LAYERS"))
        for (auto* e : parent->getChildWithTagNameIterator ("LAYER"))
        {
            CustomLayer layer;
            layer.name = e->getStringAttribute ("name", "Custom");
            juce::StringArray ids;
            ids.addTokens (e->getStringAttribute ("channels"), ",", "");
            for (auto id : ids)
            {
                int ch = id.getIntValue() - 1;
                if (juce::isPositiveAndBelow (ch, hl::maxStrips)
                    && std::find (layer.channels.begin(), layer.channels.end(), ch) == layer.channels.end())
                    layer.channels.push_back (ch);
            }
            if (! layer.channels.empty()) customLayers.push_back (std::move (layer));
        }
}

void MainComponent::handleMidiAction (const juce::String& target, float value)
{
    const auto channelText = target.fromFirstOccurrenceOf ("Canal ", false, false)
                                  .upToFirstOccurrenceOf (" · ", false, false);
    const int stripIndex = channelText.getIntValue() - 1;
    if (! juce::isPositiveAndBelow (stripIndex, engine.getNumStrips()))
        return;

    auto& strip = engine.getStrip (stripIndex);
    if (target.endsWith ("· MUTE"))
    {
        strip.muted.store (value >= 0.5f);
        engine.touchRouting();
    }
    else if (target.endsWith ("· FADER"))
    {
        const float db = juce::jmap (juce::jlimit (0.0f, 1.0f, value), -60.0f, 12.0f);
        strip.outputGain.store (juce::Decibels::decibelsToGain (db));
        engine.touchRouting();
    }
    else if (target.endsWith ("· GAIN IN"))
    {
        const float db = juce::jmap (juce::jlimit (0.0f, 1.0f, value), -60.0f, 12.0f);
        strip.inputGain.store (juce::Decibels::decibelsToGain (db));
        engine.touchRouting();
    }
}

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

//==============================================================================
/** Espera a que el usuario toque un control dentro de la interfaz de un plugin y avisa de que parametro es. */
class ParamTouchListener : public juce::AudioProcessorListener
{
public:
    ParamTouchListener (juce::AudioProcessor& p, std::function<void (int)> onTouched)
        : processor (p), callback (std::move (onTouched)), armedAt (juce::Time::getMillisecondCounter())
    {
        processor.addListener (this);
    }

    ~ParamTouchListener() override
    {
        alive->store (false);
        processor.removeListener (this);
    }

    void audioProcessorParameterChanged (juce::AudioProcessor*, int index, float) override
    {
        // Se ignoran los primeros instantes y los parametros no automatizables (medidores, lecturas...).
        if (juce::Time::getMillisecondCounter() - armedAt < 300)
            return;

        auto& params = processor.getParameters();

        if (juce::isPositiveAndBelow (index, params.size()) && ! params[index]->isAutomatable())
            return;

        fire (index);
    }

    void audioProcessorChanged (juce::AudioProcessor*, const ChangeDetails&) override {}

    void audioProcessorParameterChangeGestureBegin (juce::AudioProcessor*, int index) override   { fire (index); }

private:
    void fire (int index)
    {
        if (fired.exchange (true))
            return;

        auto flag = alive;
        auto cb = callback;
        juce::MessageManager::callAsync ([flag, cb, index] { if (flag->load() && cb) cb (index); });
    }

    juce::AudioProcessor& processor;
    std::function<void (int)> callback;
    juce::uint32 armedAt;
    std::atomic<bool> fired { false };
    std::shared_ptr<std::atomic<bool>> alive = std::make_shared<std::atomic<bool>> (true);
};

MainComponent::MainComponent()
    : dataDir (makeDataDir()),
      library (formatManager, dataDir),
      libraryPanel (library, [this] (const juce::PluginDescription& d) { loadPluginInto (selectedStrip, d); }),
      routingPanel (engine),
      setupPanel (engine.deviceManager),
      midiOverlay (midiMapper,
                   [this] { return collectMidiTargets(); },
                   [this] (const juce::String& id, bool rightClick) { return handleMidiTargetClick (id, rightClick); })
{
    juce::addDefaultFormatsToManager (formatManager);

    audioSettingsFile = dataDir.getChildFile ("audio.xml");
    autosaveFile      = dataDir.getChildFile ("ultima-sesion.xml");

    engine.initialiseAudio (audioSettingsFile);

    // MIDI: se escuchan todos los controladores activados en SETUP.
    midiMapFile = dataDir.getChildFile ("midi-map.xml");
    midiOutFile = dataDir.getChildFile ("midi-salida.txt");
    midiSettingsFile = dataDir.getChildFile ("midi-ajustes.txt");
    midiPickup = ! midiSettingsFile.existsAsFile() || midiSettingsFile.loadFileAsString().trim() != "pickup=0";
    engine.deviceManager.addMidiInputDeviceCallback ({}, &midiMapper);
    midiMapper.load (midiMapFile);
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

    rackExpandButton.setButtonText ("AMPLIAR");
    rackExpandButton.setTooltip (hl::T ("Oculta los paneles de ganancia para dar todo el sitio posible a la interfaz del plugin"));
    rackExpandButton.setClickingTogglesState (true);
    rackExpandButton.setColour (juce::TextButton::buttonColourId, hl::colours::header);
    rackExpandButton.setColour (juce::TextButton::buttonOnColourId, hl::colours::accent);
    rackExpandButton.setColour (juce::TextButton::textColourOffId, hl::colours::text);
    rackExpandButton.setColour (juce::TextButton::textColourOnId, juce::Colours::white);
    rackExpandButton.onClick = [this]
    {
        rackExpandedUser = rackExpandButton.getToggleState();
        rackScaleFailed.clear();

        if (rackEditorPlugin != nullptr && rackEditorSlot >= 0)
            showRackPlugin (rackEditorSlot);                  // se vuelve a calcular el sitio
        else if (rackTooBigSlot >= 0)
            showRackPlugin (rackTooBigSlot);
        else
            layoutRackAll();
    };
    rackView.addAndMakeVisible (rackExpandButton);

    rackFullscreenButton.setButtonText (hl::T ("PANT. COMPLETA"));
    rackFullscreenButton.setTooltip (hl::T ("Pantalla completa: quita el borde de la ventana y la barra de tareas para ganar sitio"));
    rackFullscreenButton.setColour (juce::TextButton::buttonColourId, hl::colours::header);
    rackFullscreenButton.setColour (juce::TextButton::textColourOffId, hl::colours::text);
    rackFullscreenButton.onClick = [this]
    {
        if (auto* window = findParentComponentOfClass<juce::DocumentWindow>())
        {
            window->setFullScreen (! window->isFullScreen());
            rackFullscreenButton.setButtonText (window->isFullScreen() ? hl::T ("SALIR PANT. COMPL.") : hl::T ("PANT. COMPLETA"));
        }
    };
    rackView.addAndMakeVisible (rackFullscreenButton);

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

    // --- MIDI ---
    midiButton.setClickingTogglesState (true);
    midiButton.setColour (juce::TextButton::buttonColourId, hl::colours::header);
    midiButton.setColour (juce::TextButton::buttonOnColourId, juce::Colour (0xffe6a817));
    midiButton.setColour (juce::TextButton::textColourOffId, hl::colours::text);
    midiButton.setColour (juce::TextButton::textColourOnId, juce::Colours::black);
    midiButton.setTooltip (hl::T ("Modo MIDI: pulsa un control de la pantalla y mueve o pulsa algo de tu controlador Akai para asignarlo"));
    midiButton.onClick = [this] { setMidiLearn (midiButton.getToggleState()); };
    addAndMakeVisible (midiButton);

    addChildComponent (midiOverlay);
    midiOverlay.setExcluded (&midiButton);

    midiMapper.onChange = [this]
    {
        midiOverlay.repaint();
        midiMapper.save (midiMapFile);
        setupPanel.setMidiInfo (midiMapper.getNumBindings());
    };

    midiMapper.onActivity = [this] (const juce::String& text)
    {
        setupPanel.setMidiActivity (text);

        if (midiMapper.isLearnMode() && midiMapper.getArmed().isEmpty() && paramLearner == nullptr)
        {
            midiHint = hl::T ("MIDI · último mensaje: ") + text;
            updateStatus();
        }
    };

    setupPanel.onMidiOutput = [this] (const juce::String& id) { openMidiOutput (id); };
    setupPanel.onClearMidi  = [this] { midiMapper.clearAll(); };
    setupPanel.setMidiPickup (midiPickup);
    setupPanel.onMidiPickup = [this] (bool enabled)
    {
        midiPickup = enabled;
        midiPicked.clear();
        midiSettingsFile.replaceWithText (enabled ? "pickup=1" : "pickup=0");
    };
    setupPanel.setMidiInfo (midiMapper.getNumBindings());

    if (midiOutFile.existsAsFile())
    {
        const auto savedOut = midiOutFile.loadFileAsString().trim();
        openMidiOutput (savedOut);
        setupPanel.setMidiOutputSelection (savedOut);
    }

    setupPanel.onNumStrips      = [this] (int n) { requestNumStrips (n); };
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
    paramLearner.reset();
    engine.deviceManager.removeMidiInputDeviceCallback ({}, &midiMapper);
    midiMapper.save (midiMapFile);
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

    midiButton.setBounds (header.removeFromLeft (64).reduced (4, 11));
    statusLabel.setBounds (header.reduced (8, 12));
    midiOverlay.setBounds (getLocalBounds());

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
    midiPicked.clear();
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
    midiPicked.clear();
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
    if (midiMapper.isLearnMode())
    {
        const auto hint = midiHint.isNotEmpty() ? midiHint
                                                : hl::T ("MODO MIDI · haz clic en un control y mueve o pulsa algo del controlador · clic derecho: quitar");

        if (statusLabel.getText() != hint)
            statusLabel.setText (hint, juce::dontSendNotification);

        return;
    }

    if (juce::Time::getMillisecondCounter() < midiNoticeUntil)
    {
        if (statusLabel.getText() != midiNotice)
            statusLabel.setText (midiNotice, juce::dontSendNotification);

        return;
    }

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
        updateMidiFeedback();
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
    paramLearner.reset();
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
    paramLearner.reset();
    auto& st = engine.getStrip (stripIndex);

    if (! juce::isPositiveAndBelow (slotIndex, st.slots.size()))
        return;

    rackKnownSize.erase (st.slots.getUnchecked (slotIndex)->plugin.get());
    rackScaleFailed.erase (st.slots.getUnchecked (slotIndex)->plugin.get());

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
    paramLearner.reset();
    pending.clear();
    failedPlugins.clear();
    rackKnownSize.clear();
    rackScaleFailed.clear();
    releaseRackEditor();
    windows.clear();      // primero se cierran los editores...

    restoreCustomLayersFromXml (root);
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

MainComponent::RackAreas MainComponent::computeRackAreas (bool compact, bool expanded) const
{
    // Tres niveles de sitio para la interfaz del plugin:
    //  - normal:   lista de plugins a la izquierda y paneles de ganancia de 150 px
    //  - compacto: lista de plugins en la fila de arriba y paneles de 132 px
    //  - ampliado: sin paneles de ganancia, solo la fila de arriba
    const bool tight = compact || expanded;

    RackAreas a;
    auto rr = rackView.getLocalBounds().reduced (tight ? 4 : 6, tight ? 2 : 4);

    auto top = rr.removeFromTop (tight ? 28 : 30);
    a.detach = top.removeFromRight (3 * 104 + 12);                 // AMPLIAR | PANT. COMPLETA | VENTANA
    top.removeFromRight (6);
    rr.removeFromTop (tight ? 2 : 4);

    if (! expanded)
    {
        const int panelW = compact ? 132 : 150;
        a.inPanel = rr.removeFromLeft (panelW);
        rr.removeFromLeft (compact ? 4 : 6);
        a.outPanel = rr.removeFromRight (panelW);
        rr.removeFromRight (compact ? 4 : 6);
    }

    if (tight)
    {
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
    auto tryMode = [this, w, h] (bool compact, bool expanded)
    {
        const auto area = computeRackAreas (compact, expanded).editor;

        if (w > area.getWidth() || h > area.getHeight())
            return false;

        rackCompact = compact;
        rackExpanded = expanded;
        return true;
    };

    if (! rackExpandedUser)
    {
        if (tryMode (false, false)) return true;
        if (tryMode (true, false))  return true;
    }

    return tryMode (true, true);
}

void MainComponent::showRackTooBig (const juce::String& pluginName, int w, int h)
{
    releaseRackEditor();
    rackCompact = false;
    rackExpanded = false;
    rackScalePending = false;
    rackTooBigSlot = rackLastSlot[(size_t) selectedStrip];
    rackTooBigW = w;
    rackTooBigH = h;
    const auto area = computeRackAreas (true, true).editor;       // el hueco mayor posible

    setRackNotice (hl::T ("«") + pluginName + hl::T ("» tiene una interfaz de ") + juce::String (w) + " x " + juce::String (h)
                   + hl::T (" píxeles y este plugin no admite reducirse. Ni ampliando solo hay sitio para ") + juce::String (area.getWidth()) + " x "
                   + juce::String (area.getHeight()) + ".\n\n"
                   + hl::T ("Prueba PANT. COMPLETA o agranda la ventana; o pulsa VENTANA para abrirlo aparte\n(la ventana se puede llevar a otra pantalla)."));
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

    // Si hay un editor y ya no cabe (se ha reducido la ventana), se retira con un aviso.
    // (Mientras se comprueba si el plugin admite reducirse, no.)
    if (rackEditor != nullptr && rackEditorPlugin != nullptr && ! rackScalePending
         && ! fitRackLayoutFor (rackEditorNativeW, rackEditorNativeH))
        showRackTooBig (rackEditorPlugin->getName(), rackEditorNativeW, rackEditorNativeH);

    const bool expanded = rackExpanded || rackExpandedUser;
    const bool compact = rackCompact || expanded;
    const auto a = computeRackAreas (compact, expanded);

    rackTitle.setBounds (a.title);

    {
        auto buttons = a.detach;
        rackExpandButton.setBounds (buttons.removeFromLeft (104));
        buttons.removeFromLeft (6);
        rackFullscreenButton.setBounds (buttons.removeFromLeft (104));
        buttons.removeFromLeft (6);
        rackDetachButton.setBounds (buttons);
    }

    rackExpandButton.setToggleState (expanded, juce::dontSendNotification);
    rackInPanel.setVisible (! expanded);
    rackOutPanel.setVisible (! expanded);
    rackInPanel.setBounds (a.inPanel);
    rackOutPanel.setBounds (a.outPanel);

    auto list = a.list;

    if (compact)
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
    // y acaban mas grandes que lo pedido (y se salen del hueco). Solo se centra el que tiene.
    const int w = rackEditorHolder.getWidth();
    const int h = rackEditorHolder.getHeight();
    const int ew = rackEditor->getWidth();
    const int eh = rackEditor->getHeight();

    if (! rackScalePending)
    {
        rackEditorNativeW = juce::jmax (1, ew);
        rackEditorNativeH = juce::jmax (1, eh);
    }

    rackEditor->setTopLeftPosition (juce::jmax (0, (w - ew) / 2), juce::jmax (0, (h - eh) / 2));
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
    rackExpanded = false;
    rackScalePending = false;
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
    rackExpanded = false;
    rackScalePending = false;
    rackTooBigSlot = -1;
    ++rackProbeToken;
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

    // Si ya se comprobo que este plugin no admite reducirse y no cabe, se avisa sin crear su interfaz.
    const auto failed = rackScaleFailed.find (plugin);

    if (failed != rackScaleFailed.end() && ! fitRackLayoutFor (failed->second.x, failed->second.y))
    {
        showRackTooBig (plugin->getName(), failed->second.x, failed->second.y);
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
    rackBaseW = juce::jmax (1, rackEditor->getWidth());
    rackBaseH = juce::jmax (1, rackEditor->getHeight());
    rackEditorNativeW = rackBaseW;
    rackEditorNativeH = rackBaseH;
    rackScaleValue = 1.0f;
    rackKnownSize[plugin] = { rackBaseW, rackBaseH, rackEditor->isResizable() };

    // 1) A tamano real, en el diseno que le quepa (normal -> compacto -> ampliado).
    if (! fitRackLayoutFor (rackBaseW, rackBaseH))
    {
        // 2) No cabe ni ampliando: se le pide al propio plugin que se dibuje mas pequeno.
        //    (Casi todos los plugins modernos admiten esto; si no lo admite, se avisa mas abajo.)
        const auto area = computeRackAreas (true, true).editor;
        const float s = juce::jmin ((float) area.getWidth() / (float) rackBaseW,
                                    (float) area.getHeight() / (float) rackBaseH) * 0.985f;

        if (s < 0.45f)                                  // demasiado pequeno para ser util
        {
            const auto name = plugin->getName();
            showRackTooBig (name, rackBaseW, rackBaseH);
            layoutRackAll();
            return;
        }

        rackScaleValue = s;
        rackEditorNativeW = juce::roundToInt ((float) rackBaseW * s);
        rackEditorNativeH = juce::roundToInt ((float) rackBaseH * s);
        fitRackLayoutFor (rackEditorNativeW, rackEditorNativeH);      // fija el diseno (ampliado)

        // Se avisa al plugin ANTES de mostrarlo: asi abre su ventana ya al tamano reducido.
        rackEditor->setScaleFactor (s);
        rackScalePending = true;

        const int token = ++rackProbeToken;
        juce::Component::SafePointer<MainComponent> safe (this);
        juce::Timer::callAfterDelay (900, [safe, token] { if (safe != nullptr) safe->finishRackScaleProbe (token); });
    }

    rackEditorHolder.addAndMakeVisible (*rackEditor);
    rackEditor->addComponentListener (this);
    layoutRackAll();
}

void MainComponent::finishRackScaleProbe (int token)
{
    if (token != rackProbeToken || ! rackScalePending || rackEditor == nullptr || rackEditorPlugin == nullptr)
        return;

    rackScalePending = false;
    const int w = rackEditor->getWidth();
    const int h = rackEditor->getHeight();
    rackEditorNativeW = juce::jmax (1, w);
    rackEditorNativeH = juce::jmax (1, h);

    if (fitRackLayoutFor (w, h))
    {
        layoutRackAll();                                // el plugin se redujo y cabe
        return;
    }

    // El plugin no ha reducido su interfaz (no admite escalado): se deja como estaba y se avisa.
    auto* plugin = rackEditorPlugin;
    const auto name = plugin->getName();
    rackEditor->setScaleFactor (1.0f);
    rackScaleFailed[plugin] = { rackBaseW, rackBaseH };
    showRackTooBig (name, rackBaseW, rackBaseH);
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
    midiPicked.clear();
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


//==============================================================================
// MIDI: asignacion al estilo Resolume

void MainComponent::setMidiLearn (bool shouldLearn)
{
    midiMapper.setLearnMode (shouldLearn);
    paramLearner.reset();
    midiHint = {};
    midiButton.setToggleState (shouldLearn, juce::dontSendNotification);
    midiOverlay.setVisible (shouldLearn);

    if (shouldLearn)
        midiOverlay.toFront (false);

    updateStatus();
}

std::vector<MidiLearnOverlay::Target> MainComponent::collectMidiTargets()
{
    using T = MidiLearnOverlay::Target;
    std::vector<T> t;

    // Navegacion (visible siempre)
    juce::TextButton* tabs[] = { &overviewTab, &rackTab, &showTab, &patchTab, &setupTab };

    for (int i = 0; i < 5; ++i)
        t.push_back ({ "page:" + juce::String (i), tabs[i], {} });

    t.push_back ({ "nav:prev", &previousChannelButton, {} });
    t.push_back ({ "nav:next", &nextChannelButton, {} });

    for (size_t i = 0; i < layerButtons.size(); ++i)
        t.push_back ({ "layer:" + juce::String ((int) i), layerButtons[i].get(), {} });

    for (size_t i = 0; i < customLayerButtons.size(); ++i)
        t.push_back ({ "custom:" + juce::String ((int) i), customLayerButtons[i].get(), {} });

    t.push_back ({ "act:save", &showSaveButton, {} });

    // Canales visibles (OVERVIEW): se asignan por POSICION en pantalla, igual que Resolume asigna
    // por casilla. Asi un mismo mando sirve para cualquier capa (1-16, 17-32, CUSTOM...).
    if (page == Page::overview)
    {
        for (size_t k = 0; k < stripComps.size(); ++k)
        {
            for (auto& control : stripComps[k]->getMidiControls())
            {
                const auto base = "strip:" + juce::String ((int) k) + ":";

                if (control.kind.startsWith ("slot"))
                {
                    if (control.kind.substring (4).getIntValue() >= engine.getStrip (stripComps[k]->getIndex()).slots.size())
                        continue;                  // casilla vacia: nada que asignar

                    const auto slotId = base + "slot:" + control.kind.substring (4);
                    t.push_back ({ slotId, control.component, slotId + ":" });
                }
                else
                {
                    t.push_back ({ base + control.kind, control.component, {} });
                }
            }
        }
    }

    // RACK: los mandos actuan sobre el canal seleccionado
    if (page == Page::rack)
    {
        t.push_back ({ "sel:in", &rackInPanel.getFaderComponent(), {} });
        t.push_back ({ "sel:out", &rackOutPanel.getFaderComponent(), {} });
        t.push_back ({ "sel:mute", &rackOutPanel.getMuteComponent(), {} });

        for (size_t i = 0; i < rackPluginButtons.size(); ++i)
        {
            const auto slotId = "rack:slot:" + juce::String ((int) i);
            t.push_back ({ slotId, rackPluginButtons[i].get(), slotId + ":" });
        }
    }

    return t;
}

bool MainComponent::handleMidiTargetClick (const juce::String& id, bool rightClick)
{
    const auto parts = juce::StringArray::fromTokens (id, ":", "");
    const bool isSlot = (parts[0] == "strip" && parts.size() == 4 && parts[2] == "slot")
                         || (parts[0] == "rack" && parts.size() == 3 && parts[1] == "slot");

    if (! isSlot)
        return false;

    paramLearner.reset();
    midiHint = {};

    if (rightClick)
        midiMapper.clearBindingsWithPrefix (id + ":");
    else
        showMidiSlotMenu (id);

    return true;
}

bool MainComponent::resolveSlotId (const juce::String& slotId, int& stripIndex, int& slotIndex) const
{
    const auto parts = juce::StringArray::fromTokens (slotId, ":", "");

    if (parts[0] == "strip" && parts.size() >= 4)
    {
        const int k = parts[1].getIntValue();

        if (! juce::isPositiveAndBelow (k, (int) stripComps.size()))
            return false;

        stripIndex = stripComps[(size_t) k]->getIndex();
        slotIndex = parts[3].getIntValue();
        return true;
    }

    if (parts[0] == "rack" && parts.size() >= 3)
    {
        stripIndex = selectedStrip;
        slotIndex = parts[2].getIntValue();
        return true;
    }

    return false;
}

void MainComponent::showMidiSlotMenu (const juce::String& slotId)
{
    int stripIndex = 0, slotIndex = 0;

    if (! resolveSlotId (slotId, stripIndex, slotIndex)
         || ! juce::isPositiveAndBelow (slotIndex, engine.getStrip (stripIndex).slots.size()))
    {
        midiHint = hl::T ("MIDI · esa casilla no tiene ningún plugin");
        updateStatus();
        return;
    }

    const bool inRack = slotId.startsWith ("rack:");

    juce::PopupMenu menu;
    menu.addSectionHeader (engine.getStrip (stripIndex).slots.getUnchecked (slotIndex)->name);
    menu.addItem (1, hl::T ("Asignar BYPASS (activar / desactivar el plugin)"));

    if (inRack)
        menu.addItem (2, hl::T ("Asignar SELECCIONAR este plugin en RACK"));

    menu.addItem (3, hl::T ("Asignar un PARÁMETRO del plugin (después tocas un control en su interfaz)"));
    menu.addSeparator();
    menu.addItem (4, hl::T ("Quitar las asignaciones de este plugin"));

    juce::Component::SafePointer<MainComponent> safe (this);

    menu.showMenuAsync (juce::PopupMenu::Options(), [safe, slotId] (int result)
    {
        if (safe == nullptr || result == 0)
            return;

        switch (result)
        {
            case 1: safe->midiMapper.arm (slotId + ":byp"); break;
            case 2: safe->midiMapper.arm (slotId + ":select"); break;
            case 3: safe->startParamLearn (slotId); break;
            case 4: safe->midiMapper.clearBindingsWithPrefix (slotId + ":"); break;
            default: break;
        }
    });
}

void MainComponent::startParamLearn (const juce::String& slotId)
{
    int stripIndex = 0, slotIndex = 0;

    if (! resolveSlotId (slotId, stripIndex, slotIndex)
         || ! juce::isPositiveAndBelow (slotIndex, engine.getStrip (stripIndex).slots.size()))
        return;

    auto* plugin = engine.getStrip (stripIndex).slots.getUnchecked (slotIndex)->plugin.get();
    const auto pluginName = plugin->getName();

    juce::Component::SafePointer<MainComponent> safe (this);

    paramLearner = std::make_unique<ParamTouchListener> (*plugin, [safe, slotId, plugin, pluginName] (int paramIndex)
    {
        if (safe == nullptr)
            return;

        auto& params = plugin->getParameters();
        const auto paramName = juce::isPositiveAndBelow (paramIndex, params.size()) ? params[paramIndex]->getName (40)
                                                                                    : juce::String (paramIndex);
        safe->paramLearner.reset();
        safe->midiMapper.arm (slotId + ":param:" + juce::String (paramIndex));
        safe->midiHint = hl::T ("MIDI · parámetro «") + paramName + hl::T ("» elegido. Ahora mueve el mando del controlador.");
        safe->updateStatus();
    });

    midiHint = hl::T ("MIDI · mueve un control DENTRO de la interfaz de «") + pluginName
               + hl::T ("» (déjala abierta en RACK o en una ventana)");
    updateStatus();
}

void MainComponent::applySlotAction (int stripIndex, int slotIndex, const juce::String& action, float v, bool isNote)
{
    auto& st = engine.getStrip (stripIndex);

    if (! juce::isPositiveAndBelow (slotIndex, st.slots.size()))
        return;

    auto* plugin = st.slots.getUnchecked (slotIndex)->plugin.get();

    if (action == "byp")
    {
        const bool current = st.slots.getUnchecked (slotIndex)->bypassed.load();
        engine.setBypassed (stripIndex, slotIndex, isNote ? ! current : v >= 0.5f);
    }
    else if (action == "select")
    {
        if (isNote || v >= 0.5f)
        {
            if (stripIndex != selectedStrip)
                selectStrip (stripIndex);

            if (page != Page::rack)
                setPage (Page::rack);

            showRackPlugin (slotIndex);
        }
    }
    else if (action.startsWith ("param:"))
    {
        auto& params = plugin->getParameters();
        const int p = action.fromFirstOccurrenceOf ("param:", false, false).getIntValue();

        if (juce::isPositiveAndBelow (p, params.size()))
            params[p]->setValueNotifyingHost (isNote ? (params[p]->getValue() < 0.5f ? 1.0f : 0.0f) : v);
    }
}

void MainComponent::midiControl (const juce::String& id, float v, bool isNote)
{
    const auto parts = juce::StringArray::fromTokens (id, ":", "");
    const bool trigger = isNote || v >= 0.5f;

    if (! isNote && ! passesPickup (id, v))
        return;

    if (parts[0] == "page")
    {
        if (trigger)
            setPage ((Page) juce::jlimit (0, 4, parts[1].getIntValue()));
    }
    else if (parts[0] == "layer")
    {
        if (trigger && page == Page::overview)
            showLayer (parts[1].getIntValue());
    }
    else if (parts[0] == "custom")
    {
        if (trigger && page == Page::overview)
            showCustomLayer (parts[1].getIntValue());
    }
    else if (parts[0] == "nav")
    {
        if (trigger)
            selectStrip (selectedStrip + (parts[1] == "prev" ? -1 : 1));
    }
    else if (parts[0] == "act")
    {
        if (trigger && parts[1] == "save")
            quickSave();
    }
    else if (parts[0] == "sel")
    {
        auto& st = engine.getStrip (selectedStrip);

        if (parts[1] == "in" || parts[1] == "out")
        {
            const float db = isNote ? 0.0f : rackgain::minDb + v * (rackgain::maxDb - rackgain::minDb);
            (parts[1] == "in" ? st.inputGain : st.outputGain).store (rackgain::dbToGain (db));
            engine.touchRouting();
        }
        else if (parts[1] == "mute")
        {
            st.muted.store (isNote ? ! st.muted.load() : v >= 0.5f);
            engine.touchRouting();
        }
    }
    else if (parts[0] == "rack" && parts[1] == "slot")
    {
        // rack:slot:J:accion[:param:P]
        applySlotAction (selectedStrip, parts[2].getIntValue(), id.fromFirstOccurrenceOf ("rack:slot:" + parts[2] + ":", false, false), v, isNote);
    }
    else if (parts[0] == "strip")
    {
        const int k = parts[1].getIntValue();

        if (! juce::isPositiveAndBelow (k, (int) stripComps.size()))
            return;                       // en esta capa no hay tantos canales

        auto& comp = *stripComps[(size_t) k];

        if (parts[2] == "slot")
            applySlotAction (comp.getIndex(), parts[3].getIntValue(),
                             id.fromFirstOccurrenceOf ("strip:" + parts[1] + ":slot:" + parts[3] + ":", false, false), v, isNote);
        else
            comp.applyMidi (parts[2], v, isNote);
    }

    if (! isNote)
    {
        const float after = currentNormalized (id);

        if (after >= 0.0f)
            midiApplied[id] = after;
    }

    // Los canales y paneles se actualizan solos unas veces por segundo; se adelanta para que se vea al instante.
    for (auto& c : stripComps)
        c->refreshState();

    if (page == Page::rack)
    {
        rackInPanel.refresh();
        rackOutPanel.refresh();
    }
}

bool MainComponent::queryMidiState (const juce::String& id) const
{
    const auto t = juce::StringArray::fromTokens (id, ":", "");

    if (t[0] == "page")    return (int) page == t[1].getIntValue();
    if (t[0] == "layer")   return currentCustomLayer < 0 && currentLayer == t[1].getIntValue();
    if (t[0] == "custom")  return currentCustomLayer == t[1].getIntValue();

    if (t[0] == "sel" && t[1] == "mute")
        return engine.getStrip (selectedStrip).muted.load();

    if (t[0] == "strip" && juce::isPositiveAndBelow (t[1].getIntValue(), (int) stripComps.size()))
    {
        const int s = stripComps[(size_t) t[1].getIntValue()]->getIndex();
        const auto& st = engine.getStrip (s);

        if (t[2] == "mute")    return st.muted.load();
        if (t[2] == "select")  return s == selectedStrip;

        if (t[2] == "slot" && t[4] == "byp")
        {
            const int j = t[3].getIntValue();
            return j < st.slots.size() && st.slots.getUnchecked (j)->bypassed.load();
        }
    }

    if (t[0] == "rack" && t[1] == "slot")
    {
        const int j = t[2].getIntValue();
        const auto& st = engine.getStrip (selectedStrip);

        if (t[3] == "select")  return rackLastSlot[(size_t) selectedStrip] == j && page == Page::rack;
        if (t[3] == "byp")     return j < st.slots.size() && st.slots.getUnchecked (j)->bypassed.load();
    }

    return false;
}

void MainComponent::updateMidiFeedback()
{
    if (midiOutput == nullptr)
        return;

    // Los pads asignados (notas) se encienden o apagan segun el estado del control, como hace Resolume.
    for (const auto& b : midiMapper.getBindings())
    {
        if (b.type != 1)
            continue;

        const bool state = queryMidiState (b.id);
        const auto key = juce::String (b.channel) + ":" + juce::String (b.number);
        const auto it = midiLedState.find (key);

        if (it != midiLedState.end() && it->second == state)
            continue;

        midiLedState[key] = state;
        midiOutput->sendMessageNow (juce::MidiMessage::noteOn (b.channel, b.number, (juce::uint8) (state ? 127 : 0)));
    }
}

void MainComponent::openMidiOutput (const juce::String& identifier)
{
    midiOutput.reset();
    midiLedState.clear();

    if (identifier.isNotEmpty())
        midiOutput = juce::MidiOutput::openDevice (identifier);

    midiOutFile.replaceWithText (identifier);
}


// Valor actual (0..1) de un control continuo, o -1 si el control no es continuo.
float MainComponent::currentNormalized (const juce::String& id) const
{
    const auto t = juce::StringArray::fromTokens (id, ":", "");
    auto gain01 = [] (float gain) { return (rackgain::gainToDb (gain) - rackgain::minDb) / (rackgain::maxDb - rackgain::minDb); };

    auto paramValue = [this] (int stripIndex, int slot, int p) -> float
    {
        const auto& st = engine.getStrip (stripIndex);

        if (! juce::isPositiveAndBelow (slot, st.slots.size()))
            return -1.0f;

        auto& params = st.slots.getUnchecked (slot)->plugin->getParameters();
        return juce::isPositiveAndBelow (p, params.size()) ? params[p]->getValue() : -1.0f;
    };

    if (t[0] == "sel" && (t[1] == "in" || t[1] == "out"))
    {
        const auto& st = engine.getStrip (selectedStrip);
        return gain01 ((t[1] == "in" ? st.inputGain : st.outputGain).load());
    }

    if (t[0] == "strip" && juce::isPositiveAndBelow (t[1].getIntValue(), (int) stripComps.size()))
    {
        const int s = stripComps[(size_t) t[1].getIntValue()]->getIndex();

        if (t[2] == "in" || t[2] == "out")
            return gain01 ((t[2] == "in" ? engine.getStrip (s).inputGain : engine.getStrip (s).outputGain).load());

        if (t[2] == "slot" && t.size() >= 6 && t[4] == "param")
            return paramValue (s, t[3].getIntValue(), t[5].getIntValue());
    }

    if (t[0] == "rack" && t[1] == "slot" && t.size() >= 5 && t[3] == "param")
        return paramValue (selectedStrip, t[2].getIntValue(), t[4].getIntValue());

    return -1.0f;
}

// Recogida de valor: un mando fisico casi nunca esta donde esta el control de pantalla. Hasta que no
// "alcanza" el valor actual (o lo cruza), no actua; asi no hay saltos bruscos de volumen en directo.
bool MainComponent::passesPickup (const juce::String& id, float v)
{
    if (! midiPickup)
        return true;

    const float cur = currentNormalized (id);

    if (cur < 0.0f)
        return true;                                   // no es un control continuo

    const auto lastIt = midiLastValue.find (id);
    const bool hasLast = lastIt != midiLastValue.end();
    const float last = hasLast ? lastIt->second : v;
    midiLastValue[id] = v;

    bool& picked = midiPicked[id];

    // Si el valor ya no es el que dejo el ultimo mensaje MIDI, alguien lo movio por otro lado
    // (en pantalla, desde otra capa...): el mando tiene que volver a engancharlo.
    if (picked)
    {
        const auto applied = midiApplied.find (id);

        if (applied != midiApplied.end() && std::abs (cur - applied->second) > 0.05f)
            picked = false;
    }

    if (picked)
        return true;

    const bool near = std::abs (v - cur) <= 0.04f;
    const bool crossed = hasLast && (last - cur) * (v - cur) <= 0.0f;

    if (near || crossed)
    {
        picked = true;
        return true;
    }

    const bool isGain = id.endsWith (":in") || id.endsWith (":out");
    const auto target = isGain ? juce::String (rackgain::minDb + cur * (rackgain::maxDb - rackgain::minDb), 1) + " dB"
                               : juce::String (juce::roundToInt (cur * 100.0f)) + " %";

    midiNotice = hl::T ("MIDI · lleva el mando hasta ") + target + hl::T (" para engancharlo");
    midiNoticeUntil = juce::Time::getMillisecondCounter() + 2500;
    updateStatus();
    return false;
}

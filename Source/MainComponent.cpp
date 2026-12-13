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
      setupPanel (engine.deviceManager)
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
        engine.getStrip (selectedStrip).name = headerName.getText();
        engine.touchRouting();
    };
    addAndMakeVisible (headerName);

    headerInfo.setFont (juce::FontOptions (12.0f));
    headerInfo.setColour (juce::Label::textColourId, hl::colours::textDim);
    addAndMakeVisible (headerInfo);

    statusLabel.setFont (juce::FontOptions (11.5f));
    statusLabel.setJustificationType (juce::Justification::centredRight);
    statusLabel.setColour (juce::Label::textColourId, hl::colours::textDim);
    addAndMakeVisible (statusLabel);

    styleTab (mixTab,   "MEZCLA");
    styleTab (patchTab, "PATCH");
    styleTab (setupTab, "SETUP");
    mixTab.onClick   = [this] { setPage (Page::mix); };
    patchTab.onClick = [this] { setPage (Page::patch); };
    setupTab.onClick = [this] { setPage (Page::setup); };

    saveButton.setButtonText ("GUARDAR");
    saveButton.setColour (juce::TextButton::buttonColourId, hl::colours::header);
    saveButton.setColour (juce::TextButton::textColourOffId, hl::colours::text);
    saveButton.onClick = [this] { quickSave(); };

    for (auto* b : { &mixTab, &patchTab, &setupTab, &saveButton })
        addAndMakeVisible (*b);

    // --- Capas ---
    layersTitle.setText ("CAPAS", juce::dontSendNotification);
    layersTitle.setFont (juce::Font (juce::FontOptions (11.0f, juce::Font::bold)));
    layersTitle.setColour (juce::Label::textColourId, hl::colours::textDim);
    layersTitle.setJustificationType (juce::Justification::centred);
    addAndMakeVisible (layersTitle);

    // --- Paginas ---
    addAndMakeVisible (mixView);
    addAndMakeVisible (libraryPanel);
    addChildComponent (routingPanel);
    addChildComponent (setupPanel);

    setupPanel.onNumStrips      = [this] (int n) { requestNumStrips (n); };
    setupPanel.onRescan         = [this] { library.startScan(); };
    setupPanel.onNewSession     = [this] { newSession(); };
    setupPanel.onOpenSession    = [this] { openSessionDialog(); };
    setupPanel.onSaveSession    = [this] { quickSave(); };
    setupPanel.onSaveSessionAs  = [this] { saveSessionAs(); };

    mixTab.setToggleState (true, juce::dontSendNotification);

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

    // Nombre del canal seleccionado (grande, a la izquierda)
    auto nameArea = header.removeFromLeft (300).reduced (10, 2);
    headerName.setBounds (nameArea.removeFromTop (32));
    headerInfo.setBounds (nameArea);

    // Pestañas
    auto tabs = header.removeFromLeft (3 * 112).reduced (0, 9);
    mixTab.setBounds (tabs.removeFromLeft (112).reduced (2, 0));
    patchTab.setBounds (tabs.removeFromLeft (112).reduced (2, 0));
    setupTab.setBounds (tabs.removeFromLeft (112).reduced (2, 0));

    // Guardar y estado (a la derecha)
    header.removeFromRight (6);
    saveButton.setBounds (header.removeFromRight (84).reduced (0, 15).withTrimmedTop (3));
    statusLabel.setBounds (header.reduced (8, 12));

    const bool isMix = (page == Page::mix);

    auto left = isMix ? r.removeFromLeft (76) : juce::Rectangle<int>();
    auto right = isMix ? r.removeFromRight (250) : juce::Rectangle<int>();

    layersTitle.setBounds (left.removeFromTop (28));
    left.removeFromTop (2);

    for (auto& b : layerButtons)
    {
        b->setBounds (left.removeFromTop (40).reduced (6, 3));
    }

    libraryPanel.setBounds (right);
    mixView.setBounds (r);
    routingPanel.setBounds (r);
    setupPanel.setBounds (r);

    layoutStrips();
}

void MainComponent::setPage (Page newPage)
{
    page = newPage;

    mixView.setVisible (page == Page::mix);
    libraryPanel.setVisible (page == Page::mix);
    layersTitle.setVisible (page == Page::mix);

    for (auto& b : layerButtons)
        b->setVisible (page == Page::mix);

    routingPanel.setVisible (page == Page::patch);
    setupPanel.setVisible (page == Page::setup);

    resized();
}

//==============================================================================
// Capas y canales

void MainComponent::rebuildLayerButtons()
{
    layerButtons.clear();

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
        b->setVisible (page == Page::mix);
        addAndMakeVisible (*b);
        layerButtons.push_back (std::move (b));
    }

    resized();
}

void MainComponent::showLayer (int layer)
{
    const int layers = juce::jmax (1, (int) layerButtons.size());
    currentLayer = juce::jlimit (0, layers - 1, layer);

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

    const int first = currentLayer * hl::stripsPerLayer;
    const int last = juce::jmin (engine.getNumStrips(), first + hl::stripsPerLayer);

    for (int i = first; i < last; ++i)
    {
        auto c = std::make_unique<ChannelStripComponent> (engine, *this, i);
        c->setSelected (i == selectedStrip);
        mixView.addAndMakeVisible (*c);
        stripComps.push_back (std::move (c));
    }

    layoutStrips();
}

void MainComponent::layoutStrips()
{
    const int w = juce::jmax (40, mixView.getWidth() / hl::stripsPerLayer);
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

    for (auto& c : stripComps)
        c->setSelected (c->getIndex() == selectedStrip);

    updateHeader();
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

    for (auto& c : stripComps)
        c->updateMeters();

    if (tick % 6 == 0)
    {
        for (auto& c : stripComps)
            c->refreshState();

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
    auto& st = engine.getStrip (stripIndex);

    if (! juce::isPositiveAndBelow (slotIndex, st.slots.size()))
        return;

    auto* plugin = st.slots.getUnchecked (slotIndex)->plugin.get();

    for (auto& w : windows)
    {
        if (w->plugin == plugin)
        {
            w->toFront (true);
            return;
        }
    }

    if (! plugin->hasEditor())
    {
        juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::InfoIcon,
                                                hl::T ("Sin interfaz"),
                                                hl::T ("Este plugin no tiene interfaz gráfica."));
        return;
    }

    auto* editor = plugin->createEditorAndMakeActive();

    if (editor == nullptr)
        return;

    juce::Component::SafePointer<MainComponent> safe (this);

    windows.push_back (std::make_unique<PluginWindow> (st.name + "  -  " + plugin->getName(), *plugin, editor,
                                                       [safe, plugin]
                                                       {
                                                           if (safe != nullptr)
                                                               safe->closeWindowLater (plugin);
                                                       }));
}

void MainComponent::requestRemovePlugin (int stripIndex, int slotIndex)
{
    auto& st = engine.getStrip (stripIndex);

    if (! juce::isPositiveAndBelow (slotIndex, st.slots.size()))
        return;

    closeWindowNow (st.slots.getUnchecked (slotIndex)->plugin.get());
    auto removed = engine.removePlugin (stripIndex, slotIndex);   // se destruye al salir
    juce::ignoreUnused (removed);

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
    windows.clear();      // primero se cierran los editores...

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

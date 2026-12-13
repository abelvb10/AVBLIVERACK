#include "MainComponent.h"
#include <algorithm>
#include <map>

namespace
{
    // Texto con acentos y enyes: los literales del codigo fuente estan en UTF-8.
    juce::String T (const char* utf8Text)
    {
        return juce::String::fromUTF8 (utf8Text);
    }

    void launchDialog (juce::Component* owner, juce::Component* content, const juce::String& title)
    {
        juce::DialogWindow::LaunchOptions options;
        options.content.setOwned (content);
        options.dialogTitle = title;
        options.componentToCentreAround = owner;
        options.dialogBackgroundColour = juce::Colour (0xff2b2e33);
        options.escapeKeyTriggersCloseButton = true;
        options.useNativeTitleBar = true;
        options.resizable = true;
        options.launchAsync();
    }
}

//==============================================================================
MainComponent::MainComponent()
{
    juce::addDefaultFormatsToManager (formatManager);

    dataDir = juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory)
                  .getChildFile ("VST3LiveHost");
    dataDir.createDirectory();

    pluginListFile    = dataDir.getChildFile ("plugins.xml");
    deadMansFile      = dataDir.getChildFile ("escaneo-plugins.tmp");
    audioSettingsFile = dataDir.getChildFile ("audio.xml");

    if (pluginListFile.existsAsFile())
        if (auto xml = juce::XmlDocument::parse (pluginListFile))
            knownPlugins.recreateFromXml (*xml);

    knownPlugins.addChangeListener (this);

    engine.initialiseAudio (audioSettingsFile);

    audioButton.setButtonText   (T ("Dispositivo de audio..."));
    pluginsButton.setButtonText (T ("Gestionar plugins..."));
    addButton.setButtonText     (T ("+ Añadir plugin"));
    openButton.setButtonText    (T ("Abrir interfaz"));
    bypassButton.setButtonText  (T ("Bypass"));
    upButton.setButtonText      (T ("Subir"));
    downButton.setButtonText    (T ("Bajar"));
    removeButton.setButtonText  (T ("Quitar"));

    for (auto* b : { &audioButton, &pluginsButton, &addButton,
                     &openButton, &bypassButton, &upButton, &downButton, &removeButton })
        addAndMakeVisible (*b);

    audioButton.onClick   = [this] { showAudioSettings(); };
    pluginsButton.onClick = [this] { showPluginManager(); };
    addButton.onClick     = [this] { showAddPluginMenu(); };

    openButton.onClick = [this] { openEditor (chainList.getSelectedRow()); };

    bypassButton.onClick = [this]
    {
        const auto row = chainList.getSelectedRow();

        if (row >= 0)
        {
            engine.setBypassed (row, ! engine.isBypassed (row));
            chainList.repaint();
        }
    };

    upButton.onClick = [this]
    {
        const auto row = chainList.getSelectedRow();

        if (row > 0)
        {
            engine.moveSlot (row, row - 1);
            chainList.updateContent();
            chainList.selectRow (row - 1);
            chainList.repaint();
        }
    };

    downButton.onClick = [this]
    {
        const auto row = chainList.getSelectedRow();

        if (row >= 0 && row < engine.getNumSlots() - 1)
        {
            engine.moveSlot (row, row + 1);
            chainList.updateContent();
            chainList.selectRow (row + 1);
            chainList.repaint();
        }
    };

    removeButton.onClick = [this]
    {
        const auto row = chainList.getSelectedRow();

        if (row >= 0)
        {
            closeWindowNow (engine.getPlugin (row));
            engine.removePlugin (row).reset();
            chainList.deselectAllRows();
            chainList.updateContent();
            chainList.repaint();
        }
    };

    chainList.setModel (this);
    chainList.setRowHeight (30);
    chainList.setColour (juce::ListBox::backgroundColourId, juce::Colour (0xff2b2e33));
    addAndMakeVisible (chainList);

    startTimerHz (25);
    setSize (760, 520);
}

MainComponent::~MainComponent()
{
    stopTimer();
    knownPlugins.removeChangeListener (this);

    // Cerrar primero las ventanas de los plugins (y sus editores).
    windows.clear();

    engine.saveAudioSettings (audioSettingsFile);
}

//==============================================================================
void MainComponent::paint (juce::Graphics& g)
{
    g.fillAll (juce::Colour (0xff202225));

    auto area = meterArea;
    drawMeter (g, area.removeFromLeft (area.getWidth() / 2), inLevel, "IN 1-2");
    drawMeter (g, area, outLevel, "OUT 1-2");
}

void MainComponent::resized()
{
    auto area = getLocalBounds().reduced (10);

    auto top = area.removeFromTop (32);
    audioButton.setBounds   (top.removeFromLeft (190));
    top.removeFromLeft (8);
    pluginsButton.setBounds (top.removeFromLeft (170));
    top.removeFromLeft (8);
    addButton.setBounds     (top.removeFromLeft (150));

    area.removeFromTop (10);

    meterArea = area.removeFromRight (110);
    area.removeFromRight (10);

    auto bottom = area.removeFromBottom (32);
    area.removeFromBottom (8);

    const auto w = bottom.getWidth() / 5;
    openButton.setBounds   (bottom.removeFromLeft (w).reduced (2, 0));
    bypassButton.setBounds (bottom.removeFromLeft (w).reduced (2, 0));
    upButton.setBounds     (bottom.removeFromLeft (w).reduced (2, 0));
    downButton.setBounds   (bottom.removeFromLeft (w).reduced (2, 0));
    removeButton.setBounds (bottom.reduced (2, 0));

    chainList.setBounds (area);
}

void MainComponent::drawMeter (juce::Graphics& g, juce::Rectangle<int> area, float level, const juce::String& label)
{
    auto labelArea = area.removeFromBottom (20);
    g.setColour (juce::Colours::white);
    g.setFont (13.0f);
    g.drawText (label, labelArea, juce::Justification::centred);

    auto bar = area.reduced (12, 0);
    g.setColour (juce::Colour (0xff111214));
    g.fillRect (bar);

    const float db = juce::Decibels::gainToDecibels (level, -60.0f);
    const float proportion = juce::jlimit (0.0f, 1.0f, juce::jmap (db, -60.0f, 0.0f, 0.0f, 1.0f));
    auto filled = bar.withTrimmedTop (juce::roundToInt ((float) bar.getHeight() * (1.0f - proportion)));

    g.setColour (db > -3.0f ? juce::Colours::red
                            : (db > -12.0f ? juce::Colours::orange : juce::Colours::limegreen));
    g.fillRect (filled);
}

void MainComponent::timerCallback()
{
    inLevel  = juce::jmax (engine.takeInputPeak(),  inLevel  * 0.88f);
    outLevel = juce::jmax (engine.takeOutputPeak(), outLevel * 0.88f);
    repaint (meterArea);
}

//==============================================================================
// ListBoxModel

int MainComponent::getNumRows()
{
    return engine.getNumSlots();
}

void MainComponent::paintListBoxItem (int row, juce::Graphics& g, int width, int height, bool rowIsSelected)
{
    if (row < 0 || row >= engine.getNumSlots())
        return;

    if (rowIsSelected)
        g.fillAll (juce::Colours::steelblue.withAlpha (0.55f));

    auto text = juce::String (row + 1) + ".  " + engine.getSlotName (row);

    if (engine.isBypassed (row))
    {
        g.setColour (juce::Colours::grey);
        text += "     [BYPASS]";
    }
    else
    {
        g.setColour (juce::Colours::white);
    }

    g.setFont (16.0f);
    g.drawText (text, 10, 0, width - 20, height, juce::Justification::centredLeft);
}

void MainComponent::listBoxItemDoubleClicked (int row, const juce::MouseEvent&)
{
    openEditor (row);
}

//==============================================================================
void MainComponent::changeListenerCallback (juce::ChangeBroadcaster*)
{
    // La lista de plugins escaneados ha cambiado: guardarla para el proximo arranque.
    if (auto xml = knownPlugins.createXml())
        xml->writeTo (pluginListFile);
}

void MainComponent::showAudioSettings()
{
    auto* selector = new juce::AudioDeviceSelectorComponent (engine.deviceManager,
                                                             0, 256,    // entradas min/max
                                                             0, 256,    // salidas min/max
                                                             false,     // opciones MIDI de entrada
                                                             false,     // selector MIDI de salida
                                                             false,     // canales como pares estereo
                                                             false);    // ocultar opciones avanzadas
    selector->setSize (540, 500);
    launchDialog (this, selector, T ("Dispositivo de audio"));
}

void MainComponent::showPluginManager()
{
    auto* list = new juce::PluginListComponent (formatManager, knownPlugins, deadMansFile, nullptr);
    list->setSize (700, 500);
    launchDialog (this, list, T ("Gestionar plugins"));
}

void MainComponent::showAddPluginMenu()
{
    const auto types = knownPlugins.getTypes();

    // Agrupamos por fabricante para que el menu sea manejable.
    std::map<juce::String, juce::PopupMenu> byManufacturer;
    int numEffects = 0;

    for (int i = 0; i < types.size(); ++i)
    {
        const auto& desc = types.getReference (i);

        if (desc.isInstrument)
            continue;

        auto name = desc.manufacturerName.isNotEmpty() ? desc.manufacturerName : juce::String ("(sin fabricante)");
        byManufacturer[name].addItem (i + 1, desc.name);
        ++numEffects;
    }

    juce::PopupMenu menu;

    if (numEffects == 0)
    {
        menu.addItem (1000000, T ("No hay plugins: pulsa \"Gestionar plugins...\" y escanea"), false, false);
    }
    else
    {
        for (auto& entry : byManufacturer)
            menu.addSubMenu (entry.first, entry.second);
    }

    juce::Component::SafePointer<MainComponent> safeThis (this);

    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&addButton),
                        [safeThis, types] (int result)
                        {
                            if (safeThis.getComponent() == nullptr)
                                return;

                            if (result > 0 && result <= types.size())
                                safeThis->loadPlugin (types.getReference (result - 1));
                        });
}

void MainComponent::loadPlugin (const juce::PluginDescription& description)
{
    juce::Component::SafePointer<MainComponent> safeThis (this);

    formatManager.createPluginInstanceAsync (description,
                                             engine.getSampleRate(),
                                             engine.getBlockSize(),
                                             [safeThis] (std::unique_ptr<juce::AudioPluginInstance> instance,
                                                         const juce::String& error)
                                             {
                                                 if (safeThis.getComponent() == nullptr)
                                                     return;

                                                 if (instance == nullptr)
                                                 {
                                                     juce::AlertWindow::showMessageBoxAsync (
                                                         juce::MessageBoxIconType::WarningIcon,
                                                         T ("No se pudo cargar el plugin"),
                                                         error);
                                                     return;
                                                 }

                                                 safeThis->engine.addPlugin (std::move (instance));
                                                 safeThis->chainList.updateContent();
                                                 safeThis->chainList.repaint();
                                             });
}

void MainComponent::openEditor (int row)
{
    auto* plugin = engine.getPlugin (row);

    if (plugin == nullptr)
        return;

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
                                                T ("Sin interfaz"),
                                                T ("Este plugin no tiene interfaz grafica."));
        return;
    }

    auto* editor = plugin->createEditorAndMakeActive();

    if (editor == nullptr)
        return;

    juce::Component::SafePointer<MainComponent> safeThis (this);

    windows.push_back (std::make_unique<PluginWindow> (*plugin, editor,
                                                       [safeThis, plugin]
                                                       {
                                                           if (safeThis.getComponent() != nullptr)
                                                               safeThis->closeWindowLater (plugin);
                                                       }));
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
    juce::Component::SafePointer<MainComponent> safeThis (this);

    juce::MessageManager::callAsync ([safeThis, plugin]
                                     {
                                         if (auto* self = safeThis.getComponent())
                                             self->closeWindowNow (plugin);
                                     });
}

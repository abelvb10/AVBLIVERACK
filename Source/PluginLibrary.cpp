#include "PluginLibrary.h"
#include <algorithm>

//==============================================================================
PluginLibrary::PluginLibrary (juce::AudioPluginFormatManager& formats, const juce::File& dataDirectory)
    : juce::Thread ("Escaneo de plugins"),
      formatManager (formats),
      listFile (dataDirectory.getChildFile ("plugins.xml")),
      deadMansFile (dataDirectory.getChildFile ("escaneo-plugins.tmp"))
{
    if (listFile.existsAsFile())
        if (auto xml = juce::XmlDocument::parse (listFile))
            knownPlugins.recreateFromXml (*xml);
}

PluginLibrary::~PluginLibrary()
{
    stopThread (10000);
}

void PluginLibrary::startScan()
{
    if (! isThreadRunning())
        startThread (juce::Thread::Priority::low);
}

juce::String PluginLibrary::getStatus() const
{
    const juce::ScopedLock sl (statusLock);
    return status;
}

void PluginLibrary::setStatus (const juce::String& newStatus)
{
    const juce::ScopedLock sl (statusLock);
    status = newStatus;
}

void PluginLibrary::saveList()
{
    if (auto xml = knownPlugins.createXml())
        xml->writeTo (listFile);
}

void PluginLibrary::run()
{
    scanning.store (true);
    setStatus (hl::T ("Buscando y verificando todos los plugins VST3..."));

    for (int i = 0; i < formatManager.getNumFormats() && ! threadShouldExit(); ++i)
    {
        auto* format = formatManager.getFormat (i);

        if (format->getName() != "VST3")
            continue;

        // Waves instala WaveShell como VST3 en la carpeta comun de Windows.
        // La añadimos explicitamente por si la lista de ubicaciones por defecto
        // del host o la configuracion del sistema no la incluye.
        auto searchPaths = format->getDefaultLocationsToSearch();

       #if JUCE_WINDOWS
        const auto programFiles = juce::SystemStats::getEnvironmentVariable (
            "ProgramW6432",
            juce::SystemStats::getEnvironmentVariable ("ProgramFiles", "C:\\Program Files"));
        const auto vst3Directory = juce::File (programFiles)
                                       .getChildFile ("Common Files")
                                       .getChildFile ("VST3");
        if (vst3Directory.isDirectory())
            searchPaths.add (vst3Directory);

        // Tambien contempla la ruta VST3 de 32 bits de Windows.
        const auto programFilesX86 = juce::SystemStats::getEnvironmentVariable (
            "ProgramFiles(x86)", "C:\\Program Files (x86)");
        const auto vst3DirectoryX86 = juce::File (programFilesX86)
                                          .getChildFile ("Common Files")
                                          .getChildFile ("VST3");
        if (vst3DirectoryX86.isDirectory())
            searchPaths.add (vst3DirectoryX86);
       #endif

        juce::PluginDirectoryScanner scanner (knownPlugins, *format,
                                              searchPaths,
                                              true, deadMansFile, false);
        juce::String current;
        int count = 0;

        // false fuerza a JUCE a volver a inspeccionar tambien los plugins ya
        // presentes en plugins.xml. Es importante para WaveShell: una entrada
        // antigua o incompleta no debe impedir que se vuelva a descubrir.
        while (! threadShouldExit() && scanner.scanNextFile (false, current))
        {
            ++count;
            setStatus (hl::T ("Escaneando: ") + current);

            if (count % 20 == 0)
                saveList();
        }

        // Waves VST3: algunos WaveShell aparecen como DLL .vst3 sueltos en
        // Windows. Los escaneamos explícitamente además del recorrido genérico,
        // para no depender de cómo JUCE recorra el directorio VST3.
       #if JUCE_WINDOWS
        if (vst3Directory.isDirectory())
        {
            juce::Array<juce::File> waveShellFiles;
            vst3Directory.findChildFiles (waveShellFiles, juce::File::findFiles,
                                          false, "WaveShell*-VST3*_x64.vst3");

            for (const auto& waveShell : waveShellFiles)
            {
                if (threadShouldExit())
                    break;

                // El módulo ARA no es el WaveShell de efectos que queremos listar.
                if (waveShell.getFileName().containsIgnoreCase ("-ARA"))
                    continue;

                const auto waveShellPath = waveShell.getFullPathName();

                setStatus (hl::T ("Reintentando Waves WaveShell: ") + waveShell.getFileName());

                // JUCE puede haber incluido el WaveShell en la lista negra
                // durante el escaneo general. scanAndAddFile omite por completo
                // cualquier ruta que siga en esa lista, incluso con rescan=false.
                // Lo quitamos antes del intento explícito para permitir la carga.
                knownPlugins.removeFromBlacklist (waveShellPath);

                juce::OwnedArray<juce::PluginDescription> waveTypes;
                const bool wavesFound = knownPlugins.scanAndAddFile (waveShellPath, false,
                                                                      waveTypes, *format);

                setStatus (hl::T ("Waves WaveShell: ") + waveShell.getFileName()
                           + " — " + juce::String (waveTypes.size())
                           + (wavesFound ? hl::T (" efectos encontrados")
                                         : hl::T (" efectos encontrados (JUCE no pudo cargar este WaveShell)")));

                // Persistir también los resultados parciales por si hay varios shells.
                saveList();
            }
        }
       #endif

        // Quitar de la biblioteca los plugins que ya no estan instalados.
        for (const auto& desc : knownPlugins.getTypes())
            if (desc.pluginFormatName == "VST3" && ! juce::File (desc.fileOrIdentifier).exists())
                knownPlugins.removeType (desc);
    }

    saveList();
    setStatus ({});
    scanning.store (false);
}

//==============================================================================
PluginLibraryPanel::PluginLibraryPanel (PluginLibrary& lib,
                                        std::function<void (const juce::PluginDescription&)> onChosen)
    : library (lib), onChosenCallback (std::move (onChosen))
{
    searchBox.setTextToShowWhenEmpty (hl::T ("Buscar plugin o fabricante..."), hl::colours::textDim);
    searchBox.addListener (this);
    searchBox.addKeyListener (this);
    addAndMakeVisible (searchBox);

    listBox.setModel (this);
    listBox.setRowHeight (24);
    listBox.setColour (juce::ListBox::backgroundColourId, hl::colours::background);
    addAndMakeVisible (listBox);

    statusLabel.setFont (juce::FontOptions (12.0f));
    statusLabel.setColour (juce::Label::textColourId, hl::colours::textDim);
    addAndMakeVisible (statusLabel);

    library.getList().addChangeListener (this);
    rebuildList();
    startTimerHz (2);
}

PluginLibraryPanel::~PluginLibraryPanel()
{
    library.getList().removeChangeListener (this);
    searchBox.removeKeyListener (this);
}

void PluginLibraryPanel::paint (juce::Graphics& g)
{
    g.fillAll (hl::colours::panel);
}

void PluginLibraryPanel::resized()
{
    auto area = getLocalBounds().reduced (6);
    searchBox.setBounds (area.removeFromTop (26));
    area.removeFromTop (4);
    statusLabel.setBounds (area.removeFromBottom (18));
    listBox.setBounds (area);
}

void PluginLibraryPanel::visibilityChanged()
{
    if (isVisible())
        searchBox.grabKeyboardFocus();
}

void PluginLibraryPanel::rebuildList()
{
    shown.clear();

    juce::StringArray tokens;
    tokens.addTokens (searchBox.getText().toLowerCase(), " ", "");
    tokens.removeEmptyStrings();

    for (const auto& desc : library.getList().getTypes())
    {
        if (desc.isInstrument)
            continue;

        const auto haystack = (desc.name + " " + desc.manufacturerName + " " + desc.category).toLowerCase();
        bool all = true;

        for (const auto& t : tokens)
            if (! haystack.contains (t))
                all = false;

        if (all)
            shown.push_back (desc);
    }

    std::sort (shown.begin(), shown.end(),
               [] (const juce::PluginDescription& a, const juce::PluginDescription& b)
               {
                   return a.name.compareIgnoreCase (b.name) < 0;
               });

    listBox.updateContent();
    listBox.repaint();

    if (! shown.empty())
        listBox.selectRow (0);

    timerCallback();
}

void PluginLibraryPanel::timerCallback()
{
    if (library.isScanning())
        statusLabel.setText (library.getStatus(), juce::dontSendNotification);
    else
        statusLabel.setText (juce::String ((int) shown.size()) + hl::T (" plugins"), juce::dontSendNotification);
}

void PluginLibraryPanel::changeListenerCallback (juce::ChangeBroadcaster*)
{
    rebuildList();
}

int PluginLibraryPanel::getNumRows()
{
    return (int) shown.size();
}

void PluginLibraryPanel::paintListBoxItem (int row, juce::Graphics& g, int width, int height, bool selected)
{
    if (! juce::isPositiveAndBelow (row, (int) shown.size()))
        return;

    if (selected)
        g.fillAll (hl::colours::accentDim);

    const auto& d = shown[(size_t) row];

    g.setColour (hl::colours::text);
    g.setFont (13.5f);
    g.drawText (d.name, 8, 0, width - 150, height, juce::Justification::centredLeft, true);

    g.setColour (hl::colours::textDim);
    g.setFont (12.0f);
    g.drawText (d.manufacturerName, width - 146, 0, 140, height, juce::Justification::centredRight, true);
}

void PluginLibraryPanel::listBoxItemClicked (int, const juce::MouseEvent&) {}

void PluginLibraryPanel::listBoxItemDoubleClicked (int row, const juce::MouseEvent&)
{
    choose (row);
}

void PluginLibraryPanel::returnKeyPressed (int row)
{
    choose (row);
}

juce::var PluginLibraryPanel::getDragSourceDescription (const juce::SparseSet<int>& selectedRows)
{
    const int row = selectedRows.size() > 0 ? selectedRows[0] : -1;

    if (! juce::isPositiveAndBelow (row, (int) shown.size()))
        return {};

    return "AVBPLUGIN:" + shown[(size_t) row].createIdentifierString();
}

void PluginLibraryPanel::textEditorTextChanged (juce::TextEditor&)
{
    rebuildList();
}

void PluginLibraryPanel::textEditorReturnKeyPressed (juce::TextEditor&)
{
    choose (listBox.getSelectedRow());
}

bool PluginLibraryPanel::keyPressed (const juce::KeyPress& key, juce::Component*)
{
    const int row = listBox.getSelectedRow();

    if (key == juce::KeyPress::downKey)
    {
        listBox.selectRow (juce::jmin (row + 1, (int) shown.size() - 1));
        return true;
    }

    if (key == juce::KeyPress::upKey)
    {
        listBox.selectRow (juce::jmax (row - 1, 0));
        return true;
    }

    return false;
}

void PluginLibraryPanel::choose (int row)
{
    if (! juce::isPositiveAndBelow (row, (int) shown.size()))
        return;

    const auto desc = shown[(size_t) row];
    auto callback = onChosenCallback;

    if (auto* box = findParentComponentOfClass<juce::CallOutBox>())
        box->dismiss();

    if (callback)
        callback (desc);
}

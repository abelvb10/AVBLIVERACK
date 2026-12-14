#include "PluginLibrary.h"
#include <algorithm>

//==============================================================================
PluginLibrary::PluginLibrary (juce::AudioPluginFormatManager& formats, const juce::File& dataDirectory)
    : juce::Thread ("Escaneo de plugins"),
      formatManager (formats),
      listFile (dataDirectory.getChildFile ("plugins.xml")),
      deadMansFile (dataDirectory.getChildFile ("escaneo-plugins.tmp")),
      wavesReportFile (dataDirectory.getChildFile ("WavesScanReport.txt"))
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

juce::String PluginLibrary::getWavesSummary() const
{
    const juce::ScopedLock sl (statusLock);
    return wavesSummary;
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

    // Crear el informe antes de iniciar el escaneo general. Así siempre queda
    // constancia del inicio, incluso si un plugin bloquea o interrumpe el escaneo.
    wavesReportFile.getParentDirectory().createDirectory();
    wavesReportFile.replaceWithText (
        "AVBLiveRack - diagnostico de escaneo Waves\\r\\n"
        "Ruta: " + wavesReportFile.getFullPathName()
        + "\\r\\nEstado: escaneo iniciado; el resultado final se añadira al terminar.\\r\\n");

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

        // Waves VST3: enumerar todos los efectos que el WaveShell expone.
       #if JUCE_WINDOWS
        juce::StringArray wavesReport;
        int totalWavesEffects = 0;
        int waveShellsChecked = 0;

        if (vst3Directory.isDirectory())
        {
            juce::Array<juce::File> waveShellFiles;
            vst3Directory.findChildFiles (waveShellFiles, juce::File::findFiles,
                                          false, "WaveShell*-VST3*_x64.vst3");

            // Waves puede instalar varios WaveShell de distintas revisiones.
            // Escanearlos todos puede bloquearse en una version antigua y ademas
            // duplicar efectos. Probamos primero la revision mas reciente y
            // dejamos las antiguas fuera de este intento.
            std::sort (waveShellFiles.begin(), waveShellFiles.end(),
                       [] (const juce::File& a, const juce::File& b)
                       {
                           return a.getFileName() > b.getFileName();
                       });

            juce::File selectedWaveShell;
            for (const auto& candidate : waveShellFiles)
                if (! candidate.getFileName().containsIgnoreCase ("-ARA"))
                {
                    selectedWaveShell = candidate;
                    break;
                }

            if (selectedWaveShell.existsAsFile())
            {
                for (const auto& candidate : waveShellFiles)
                    if (! candidate.getFileName().containsIgnoreCase ("-ARA")
                        && candidate != selectedWaveShell)
                        wavesReport.add ("Omitido en esta prueba (version anterior): "
                                         + candidate.getFileName());

                const auto& waveShell = selectedWaveShell;
                if (! threadShouldExit())
                {
                ++waveShellsChecked;
                const auto waveShellPath = waveShell.getFullPathName();
                const auto size = waveShell.getSize();

                setStatus (hl::T ("Leyendo efectos Waves: ") + waveShell.getFileName());
                knownPlugins.removeFromBlacklist (waveShellPath);

                juce::OwnedArray<juce::PluginDescription> waveTypes;
                const bool scanOk = knownPlugins.scanAndAddFile (waveShellPath, false,
                                                                  waveTypes, *format);

                // scanAndAddFile devuelve todos los tipos del contenedor.
                // Añadirlos explícitamente también evita perder entradas si
                // una versión de KnownPluginList no las conserva al escanear.
                for (auto* type : waveTypes)
                {
                    if (type != nullptr)
                    {
                        knownPlugins.addType (*type);
                        ++totalWavesEffects;
                        wavesReport.add ("  - " + type->name + " [" + type->manufacturerName
                                         + "] UID=" + juce::String (type->uniqueId));
                    }
                }

                wavesReport.insert (0, waveShell.getFileName() + " | "
                                    + juce::String (size) + " bytes | "
                                    + juce::String (waveTypes.size()) + " efectos | "
                                    + (scanOk ? "scan OK" : "scan sin tipos"));
                saveList();
                }
            }
        }

        // Cuenta los efectos Waves ya guardados, incluidos los de una exploración anterior.
        int savedWavesEffects = 0;
        for (const auto& desc : knownPlugins.getTypes())
            if (desc.pluginFormatName == "VST3"
                && (desc.manufacturerName.containsIgnoreCase ("Waves")
                    || juce::File (desc.fileOrIdentifier).getFileName().containsIgnoreCase ("WaveShell")))
                ++savedWavesEffects;

        const auto summary = "Waves: " + juce::String (savedWavesEffects)
                           + " efectos | " + juce::String (waveShellsChecked)
                           + " WaveShell encontrados";

        {
            const juce::ScopedLock sl (statusLock);
            wavesSummary = summary;
        }

        wavesReport.insert (0, summary);
        if (waveShellsChecked == 0)
            wavesReport.add ("No se encontraron WaveShell VST3 x64 en: " + vst3Directory.getFullPathName());
        if (waveShellsChecked > 0 && totalWavesEffects == 0)
            wavesReport.add ("AVISO: WaveShell encontrado, pero no enumera efectos. "
                             "Comprueba Waves Central, licencias activadas y la instalacion de los productos.");

        const bool reportSaved = wavesReportFile.replaceWithText (wavesReport.joinIntoString ("\\r\\n"));
        if (! reportSaved)
            setStatus ("No se pudo escribir el informe Waves en: "
                       + wavesReportFile.getFullPathName());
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

    for (auto* b : { &manufacturerModeButton, &categoryModeButton })
    {
        b->setClickingTogglesState (false);
        b->setColour (juce::TextButton::buttonColourId, hl::colours::header);
        b->setColour (juce::TextButton::textColourOffId, hl::colours::text);
        addAndMakeVisible (*b);
    }
    manufacturerModeButton.onClick = [this] { setGroupingMode (true); };
    categoryModeButton.onClick = [this] { setGroupingMode (false); };
    setGroupingMode (true);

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
    area.removeFromTop (5);
    auto modes = area.removeFromTop (25);
    manufacturerModeButton.setBounds (modes.removeFromLeft (modes.getWidth() / 2).reduced (1));
    categoryModeButton.setBounds (modes.reduced (1));
    area.removeFromTop (4);
    statusLabel.setBounds (area.removeFromBottom (18));
    listBox.setBounds (area);
}

void PluginLibraryPanel::visibilityChanged()
{
    if (isVisible())
        searchBox.grabKeyboardFocus();
}

juce::String PluginLibraryPanel::getCategoryFor (const juce::PluginDescription& d) const
{
    const auto source = (d.category + " " + d.name + " " + d.manufacturerName).toLowerCase();
    if (source.contains ("equal") || source.contains (" eq ") || source.startsWith ("eq ") || source.endsWith (" eq") || source.contains ("filter"))
        return "Ecualizadores y filtros";
    if (source.contains ("compress") || source.contains ("limiter") || source.contains ("gate")
        || source.contains ("dynamics") || source.contains ("expander") || source.contains ("distress"))
        return "Dinámica";
    if (source.contains ("reverb") || source.contains ("room") || source.contains ("hall"))
        return "Reverbs";
    if (source.contains ("delay") || source.contains ("echo"))
        return "Delays";
    if (source.contains ("tune") || source.contains ("pitch") || source.contains ("vocal") || source.contains ("autotune"))
        return "Afinación y voz";
    if (source.contains ("chorus") || source.contains ("flanger") || source.contains ("phaser")
        || source.contains ("modulation") || source.contains ("stereo"))
        return "Modulación y estéreo";
    if (source.contains ("saturat") || source.contains ("distort") || source.contains ("fuzz")
        || source.contains ("drive") || source.contains ("exciter"))
        return "Saturación y distorsión";
    if (source.contains ("meter") || source.contains ("analy") || source.contains ("utility"))
        return "Medición y utilidades";
    if (d.category.isNotEmpty())
        return d.category;
    return "Otros";
}

void PluginLibraryPanel::setGroupingMode (bool byManufacturer)
{
    groupByManufacturer = byManufacturer;
    manufacturerModeButton.setColour (juce::TextButton::buttonColourId,
                                      byManufacturer ? hl::colours::accentDim : hl::colours::header);
    categoryModeButton.setColour (juce::TextButton::buttonColourId,
                                  byManufacturer ? hl::colours::header : hl::colours::accentDim);
    collapsedGroups.clear();
    rebuildList();
}

void PluginLibraryPanel::rebuildList()
{
    shown.clear();
    displayRows.clear();

    juce::StringArray tokens;
    tokens.addTokens (searchBox.getText().toLowerCase(), " ", "");
    tokens.removeEmptyStrings();

    for (const auto& desc : library.getList().getTypes())
    {
        if (desc.isInstrument)
            continue;

        const auto haystack = (desc.name + " " + desc.manufacturerName + " "
                               + desc.category + " " + getCategoryFor (desc)).toLowerCase();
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
                   const auto ag = a.manufacturerName.isNotEmpty() ? a.manufacturerName : "Otros fabricantes";
                   const auto bg = b.manufacturerName.isNotEmpty() ? b.manufacturerName : "Otros fabricantes";
                   const int groupCompare = ag.compareIgnoreCase (bg);
                   return groupCompare == 0 ? a.name.compareIgnoreCase (b.name) < 0 : groupCompare < 0;
               });

    std::vector<std::pair<juce::String, std::vector<int>>> groups;
    for (int i = 0; i < (int) shown.size(); ++i)
    {
        const auto key = groupByManufacturer
                       ? (shown[(size_t) i].manufacturerName.isNotEmpty()
                              ? shown[(size_t) i].manufacturerName : "Otros fabricantes")
                       : getCategoryFor (shown[(size_t) i]);
        auto it = std::find_if (groups.begin(), groups.end(),
                                [&key] (const auto& group) { return group.first == key; });
        if (it == groups.end())
        {
            groups.push_back ({ key, {} });
            it = std::prev (groups.end());
        }
        it->second.push_back (i);
    }

    std::sort (groups.begin(), groups.end(),
               [] (const auto& a, const auto& b) { return a.first.compareIgnoreCase (b.first) < 0; });

    for (const auto& group : groups)
    {
        displayRows.push_back ({ true, group.first, group.first, -1 });
        if (collapsedGroups.contains (group.first))
            continue;
        for (const int index : group.second)
            displayRows.push_back ({ false, shown[(size_t) index].name, group.first, index });
    }

    listBox.updateContent();
    listBox.repaint();
    if (! displayRows.empty())
        listBox.selectRow (0);
    timerCallback();
}

void PluginLibraryPanel::timerCallback()
{
    if (library.isScanning())
        statusLabel.setText (library.getStatus(), juce::dontSendNotification);
    else
    {
        const auto waves = library.getWavesSummary();
        statusLabel.setText (juce::String ((int) shown.size()) + hl::T (" plugins")
                             + (waves.isNotEmpty() ? "  |  " + waves : juce::String()),
                             juce::dontSendNotification);
    }
}

void PluginLibraryPanel::changeListenerCallback (juce::ChangeBroadcaster*)
{
    rebuildList();
}

int PluginLibraryPanel::getNumRows()
{
    return (int) displayRows.size();
}

void PluginLibraryPanel::paintListBoxItem (int row, juce::Graphics& g, int width, int height, bool selected)
{
    if (! juce::isPositiveAndBelow (row, (int) displayRows.size()))
        return;

    const auto& item = displayRows[(size_t) row];
    if (item.isHeader)
    {
        g.fillAll (hl::colours::header);
        g.setColour (hl::colours::accent);
        g.fillRect (0, 0, 3, height);
        g.setColour (hl::colours::text);
        g.setFont (juce::FontOptions (13.0f).withStyle ("Bold"));
        const auto marker = collapsedGroups.contains (item.groupKey) ? "+ " : "− ";
        g.drawText (marker + item.title, 10, 0, width - 18, height, juce::Justification::centredLeft, true);
        return;
    }

    if (selected)
        g.fillAll (hl::colours::accentDim);

    const auto& d = shown[(size_t) item.pluginIndex];
    g.setColour (hl::colours::text);
    g.setFont (13.0f);
    g.drawText (d.name, 20, 0, width - 155, height, juce::Justification::centredLeft, true);
    if (groupByManufacturer)
    {
        g.setColour (hl::colours::textDim);
        g.setFont (11.5f);
        g.drawText (getCategoryFor (d), width - 150, 0, 142, height,
                    juce::Justification::centredRight, true);
    }
}

void PluginLibraryPanel::listBoxItemClicked (int row, const juce::MouseEvent&)
{
    if (! juce::isPositiveAndBelow (row, (int) displayRows.size()))
        return;
    const auto& item = displayRows[(size_t) row];
    if (item.isHeader)
    {
        if (collapsedGroups.contains (item.groupKey))
            collapsedGroups.removeString (item.groupKey);
        else
            collapsedGroups.add (item.groupKey);
        rebuildList();
    }
}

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
    if (! juce::isPositiveAndBelow (row, (int) displayRows.size()))
        return {};
    const int pluginIndex = displayRows[(size_t) row].pluginIndex;
    if (! juce::isPositiveAndBelow (pluginIndex, (int) shown.size()))
        return {};
    return "AVBPLUGIN:" + shown[(size_t) pluginIndex].createIdentifierString();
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
        listBox.selectRow (juce::jmin (row + 1, (int) displayRows.size() - 1));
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
    if (! juce::isPositiveAndBelow (row, (int) displayRows.size()))
        return;
    const int pluginIndex = displayRows[(size_t) row].pluginIndex;
    if (! juce::isPositiveAndBelow (pluginIndex, (int) shown.size()))
        return;

    const auto desc = shown[(size_t) pluginIndex];
    auto callback = onChosenCallback;

    if (auto* box = findParentComponentOfClass<juce::CallOutBox>())
        box->dismiss();

    if (callback)
        callback (desc);
}

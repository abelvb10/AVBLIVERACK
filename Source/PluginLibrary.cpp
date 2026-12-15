#include "PluginLibrary.h"
#include <algorithm>
#include <utility>

namespace
{
    const char* workerFlag = "--avb-scan";

    bool isWaveShell (const juce::String& file)
    {
        return juce::File (file).getFileName().containsIgnoreCase ("WaveShell");
    }

    bool isAraVariant (const juce::String& file)
    {
        return isWaveShell (file) && juce::File (file).getFileName().containsIgnoreCase ("-ARA");
    }

    bool isWavesType (const juce::PluginDescription& d)
    {
        return d.pluginFormatName == "VST3"
               && (d.manufacturerName.containsIgnoreCase ("Waves")
                   || juce::File (d.fileOrIdentifier).getFileName().containsIgnoreCase ("WaveShell"));
    }
}

//==============================================================================
PluginLibrary::PluginLibrary (juce::AudioPluginFormatManager& formats, const juce::File& dataDirectory)
    : juce::Thread ("Escaneo de plugins"),
      formatManager (formats),
      dataDir (dataDirectory),
      listFile (dataDirectory.getChildFile ("plugins.xml")),
      failuresFile (dataDirectory.getChildFile ("plugins-fallidos.txt")),
      wavesReportFile (dataDirectory.getChildFile ("WavesScanReport.txt"))
{
    if (listFile.existsAsFile())
        if (auto xml = juce::XmlDocument::parse (listFile))
            knownPlugins.recreateFromXml (*xml);

    // La "lista negra" de JUCE ya no se usa (era lo que dejaba fuera los WaveShell):
    // los fallos se gestionan en plugins-fallidos.txt y se reintentan desde SETUP.
    for (const auto& blacklisted : knownPlugins.getBlacklistedFiles())
        knownPlugins.removeFromBlacklist (blacklisted);

    loadFailures();
}

PluginLibrary::~PluginLibrary()
{
    stopThread (15000);
}

void PluginLibrary::startScan()
{
    if (isThreadRunning())
        return;

    // Pulsacion manual de "buscar plugins": se vuelve a intentar lo que fallo.
    if (startedOnce)
    {
        failures.clear();
        saveFailures();
    }

    startedOnce = true;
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

void PluginLibrary::loadFailures()
{
    failures.clear();

    if (failuresFile.existsAsFile())
        failures.addLines (failuresFile.loadFileAsString());

    failures.removeEmptyStrings();
}

void PluginLibrary::saveFailures()
{
    failuresFile.replaceWithText (failures.joinIntoString ("\n"));
}

void PluginLibrary::addFailure (const juce::String& file, const juce::String& reason)
{
    failures.add (file + "|" + reason);
    saveFailures();
}

//==============================================================================
// Escaneo de un plugin en un proceso aparte

bool PluginLibrary::isScanWorkerCommand (const juce::String& commandLine)
{
    return commandLine.contains (workerFlag);
}

int PluginLibrary::runScanWorker (const juce::String& commandLine)
{
    // Argumentos: --avb-scan <formato> <archivo del plugin> <archivo XML de salida>
    const auto args = juce::StringArray::fromTokens (commandLine, true);
    const int at = args.indexOf (workerFlag);

    if (at < 0 || args.size() < at + 4)
        return 2;

    const auto formatName = args[at + 1].unquoted();
    const auto pluginPath = args[at + 2].unquoted();
    const juce::File outFile (args[at + 3].unquoted());

    juce::AudioPluginFormatManager manager;
    juce::addDefaultFormatsToManager (manager);

    for (int i = 0; i < manager.getNumFormats(); ++i)
    {
        auto* format = manager.getFormat (i);

        if (format->getName() != formatName)
            continue;

        juce::OwnedArray<juce::PluginDescription> found;
        format->findAllTypesForFile (found, pluginPath);

        juce::XmlElement root ("TIPOS");

        for (auto* d : found)
            if (auto xml = d->createXml())
                root.addChildElement (xml.release());

        return root.writeTo (outFile) ? 0 : 3;
    }

    return 4;
}

bool PluginLibrary::scanOneFile (juce::AudioPluginFormat& format, const juce::String& file,
                                 juce::OwnedArray<juce::PluginDescription>& found, juce::String& reason)
{
    const auto outFile = dataDir.getChildFile ("escaneo-"
                                               + juce::String::toHexString (juce::Time::getHighResolutionTicks())
                                               + ".xml");
    outFile.deleteFile();

    juce::ChildProcess child;
    const auto exe = juce::File::getSpecialLocation (juce::File::currentExecutableFile).getFullPathName();

    // (JUCE entrecomilla solo los argumentos que llevan espacios)
    if (! child.start (juce::StringArray { exe, workerFlag, format.getName(), file, outFile.getFullPathName() }, 0))
    {
        reason = hl::T ("no se pudo lanzar el escáner");
        return false;
    }

    // Los WaveShell cargan cientos de plugins de golpe y pueden tardar muchos minutos.
    const double timeoutSeconds = isWaveShell (file) ? 30.0 * 60.0 : 120.0;
    const double started = juce::Time::getMillisecondCounterHiRes() / 1000.0;

    while (child.isRunning())
    {
        const double elapsed = juce::Time::getMillisecondCounterHiRes() / 1000.0 - started;

        if (threadShouldExit() || elapsed > timeoutSeconds)
        {
            child.kill();
            outFile.deleteFile();
            reason = threadShouldExit() ? hl::T ("cancelado")
                                        : hl::T ("tiempo agotado: se colgó al cargarlo");
            return false;
        }

        setStatus (hl::T ("Escaneando: ") + juce::File (file).getFileNameWithoutExtension()
                   + " (" + juce::String ((int) elapsed) + " s)"
                   + (isWaveShell (file) ? hl::T ("  - los WaveShell pueden tardar varios minutos") : juce::String()));
        wait (250);
    }

    const auto exitCode = child.getExitCode();
    auto xml = juce::XmlDocument::parse (outFile);
    outFile.deleteFile();

    if (exitCode != 0 || xml == nullptr)
    {
        reason = hl::T ("el plugin se cerró al cargarlo (código ") + juce::String ((int) exitCode) + ")";
        return false;
    }

    for (auto* e : xml->getChildIterator())
    {
        auto d = std::make_unique<juce::PluginDescription>();

        if (d->loadFromXml (*e))
            found.add (d.release());
    }

    if (found.isEmpty())
    {
        reason = hl::T ("no expone ningún plugin");
        return false;
    }

    return true;
}

//==============================================================================
void PluginLibrary::run()
{
    scanning.store (true);

    // El informe se crea al empezar: si algo se interrumpe, queda constancia.
    juce::StringArray wavesReport;
    int wavesShellsFound = 0;

    auto writeWavesReport = [this, &wavesReport] (const juce::String& summary)
    {
        juce::StringArray lines;
        lines.add (summary);
        lines.addArray (wavesReport);
        wavesReportFile.getParentDirectory().createDirectory();
        wavesReportFile.replaceWithText (lines.joinIntoString ("\r\n"));
    };

    auto currentWavesSummary = [this, &wavesShellsFound]
    {
        int effects = 0;

        for (const auto& d : knownPlugins.getTypes())
            if (isWavesType (d))
                ++effects;

        return "Waves: " + juce::String (effects) + " efectos | " + juce::String (wavesShellsFound) + " WaveShell encontrados";
    };

    writeWavesReport (hl::T ("Escaneo iniciado..."));
    setStatus (hl::T ("Buscando plugins VST3..."));

    for (int f = 0; f < formatManager.getNumFormats() && ! threadShouldExit(); ++f)
    {
        auto* format = formatManager.getFormat (f);

        if (format->getName() != "VST3")
            continue;

        auto searchPaths = format->getDefaultLocationsToSearch();

       #if JUCE_WINDOWS
        const auto programFiles = juce::SystemStats::getEnvironmentVariable (
            "ProgramW6432", juce::SystemStats::getEnvironmentVariable ("ProgramFiles", "C:\\Program Files"));
        const auto vst3Directory = juce::File (programFiles).getChildFile ("Common Files").getChildFile ("VST3");

        if (vst3Directory.isDirectory())
            searchPaths.add (vst3Directory);

        const auto programFilesX86 = juce::SystemStats::getEnvironmentVariable ("ProgramFiles(x86)", "C:\\Program Files (x86)");
        const auto vst3DirectoryX86 = juce::File (programFilesX86).getChildFile ("Common Files").getChildFile ("VST3");

        if (vst3DirectoryX86.isDirectory())
            searchPaths.add (vst3DirectoryX86);
       #endif

        auto files = format->searchPathsForPlugins (searchPaths, true, false);
        files.removeDuplicates (false);

        // Los WaveShell se dejan para el final (tardan mucho) y ordenados por version.
        std::stable_sort (files.begin(), files.end(), [] (const juce::String& a, const juce::String& b)
        {
            const bool as = isWaveShell (a), bs = isWaveShell (b);
            return as != bs ? ! as : (as && a.compareNatural (b) < 0);
        });

        juce::StringArray failedFiles;

        for (const auto& fl : failures)
            failedFiles.add (fl.upToFirstOccurrenceOf ("|", false, false));

        int done = 0;

        for (const auto& file : files)
        {
            if (threadShouldExit())
                break;

            ++done;
            const bool shell = isWaveShell (file);

            // Las variantes ARA de WaveShell son copias de los mismos plugins.
            if (isAraVariant (file))
            {
                wavesReport.add (hl::T ("Omitido (variante ARA, copia de los mismos plugins): ") + juce::File (file).getFileName());
                continue;
            }

            if (shell)
                ++wavesShellsFound;

            const bool upToDate = knownPlugins.isListingUpToDate (file, *format);

            if (upToDate || failedFiles.contains (file))
            {
                if (shell)
                {
                    int n = 0;

                    for (const auto& d : knownPlugins.getTypes())
                        if (d.fileOrIdentifier == file)
                            ++n;

                    wavesReport.add (juce::File (file).getFileName() + " | "
                                     + (upToDate ? juce::String (n) + hl::T (" efectos | ya escaneado antes")
                                                 : hl::T ("0 efectos | falló en un intento anterior (pulsa 'buscar plugins' para reintentar)")));
                }

                continue;
            }

            setStatus (hl::T ("Escaneando (") + juce::String (done) + "/" + juce::String (files.size()) + "): "
                       + juce::File (file).getFileNameWithoutExtension());

            const double t0 = juce::Time::getMillisecondCounterHiRes();
            juce::OwnedArray<juce::PluginDescription> found;
            juce::String reason;
            const bool ok = scanOneFile (*format, file, found, reason);
            const int seconds = (int) ((juce::Time::getMillisecondCounterHiRes() - t0) / 1000.0);

            if (threadShouldExit())
                break;

            if (ok)
            {
                for (auto* d : found)
                    knownPlugins.addType (*d);
            }
            else
            {
                addFailure (file, reason);
            }

            if (shell)
            {
                wavesReport.add (juce::File (file).getFileName() + " | " + juce::String (juce::File (file).getSize()) + " bytes | "
                                 + juce::String (found.size()) + " efectos | "
                                 + (ok ? hl::T ("escaneo correcto") : hl::T ("FALLO: ") + reason)
                                 + " | " + juce::String (seconds) + " s");

                if (ok)
                    for (auto* d : found)
                        wavesReport.add ("  - " + d->name + " [" + d->manufacturerName + "] UID=" + juce::String (d->uniqueId));

                writeWavesReport (currentWavesSummary());
            }

            saveList();
        }

        // Un mismo plugin de Waves puede estar en dos WaveShell de versiones distintas:
        // se conserva solo el del WaveShell mas reciente. (Los WaveShell NO son duplicados
        // entre si: cada uno contiene plugins distintos.)
        {
            std::vector<juce::PluginDescription> wavesTypes;

            for (const auto& d : knownPlugins.getTypes())
                if (isWavesType (d))
                    wavesTypes.push_back (d);

            for (const auto& a : wavesTypes)
                for (const auto& b : wavesTypes)
                    if (a.name == b.name && a.fileOrIdentifier != b.fileOrIdentifier
                        && juce::File (a.fileOrIdentifier).getFileName().compareNatural (juce::File (b.fileOrIdentifier).getFileName()) < 0)
                        knownPlugins.removeType (a);
        }

        // Quitar de la biblioteca los plugins que ya no estan instalados.
        for (const auto& desc : knownPlugins.getTypes())
            if (desc.pluginFormatName == "VST3" && ! juce::File (desc.fileOrIdentifier).exists())
                knownPlugins.removeType (desc);
    }

    const auto summary = currentWavesSummary();

    {
        const juce::ScopedLock sl (statusLock);
        wavesSummary = summary;
    }

    if (wavesShellsFound == 0)
        wavesReport.add (hl::T ("No se encontró ningún WaveShell VST3 en las carpetas de plugins."));

    if (! failures.isEmpty())
    {
        wavesReport.add ({});
        wavesReport.add (hl::T ("Plugins que no se pudieron cargar al escanear (todos los fabricantes):"));

        for (const auto& fl : failures)
            wavesReport.add ("  " + fl.upToFirstOccurrenceOf ("|", false, false) + "  ->  " + fl.fromFirstOccurrenceOf ("|", false, false));
    }

    writeWavesReport (summary);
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
    searchBox.setColour (juce::TextEditor::backgroundColourId, juce::Colour (0xff080d13));
    searchBox.setColour (juce::TextEditor::textColourId, hl::colours::text);
    searchBox.setColour (juce::TextEditor::outlineColourId, hl::colours::outline);
    searchBox.setColour (juce::TextEditor::focusedOutlineColourId, hl::colours::accent);
    searchBox.setColour (juce::TextEditor::highlightColourId, hl::colours::accentDim);
    searchBox.setColour (juce::TextEditor::highlightedTextColourId, juce::Colours::white);
    searchBox.setColour (juce::TextEditor::caretColourId, juce::Colours::white);
    searchBox.addListener (this);
    searchBox.addKeyListener (this);
    addAndMakeVisible (searchBox);

    categoryModeButton.setButtonText (hl::T ("CATEGORÍA"));

    for (auto* b : { &manufacturerModeButton, &categoryModeButton })
    {
        b->setLookAndFeel (&buttonLookAndFeel);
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

    liveFxTitle.setText ("LIVE FX", juce::dontSendNotification);
    liveFxTitle.setFont (juce::FontOptions (11.0f, juce::Font::bold));
    liveFxTitle.setJustificationType (juce::Justification::centred);
    liveFxTitle.setColour (juce::Label::textColourId, hl::colours::text);
    addAndMakeVisible (liveFxTitle);

    const std::pair<const char*, const char*> quickFilters[] {
        { "Reverb", "reverb" }, { "Distortion", "distortion" },
        { "Delay", "delay" }, { "Drive", "drive" },
        { "Chorus", "chorus" }, { "Filter", "filter" },
        { "Flanger", "flanger" }, { "AutoPan", "pan" },
        { "Phaser", "phaser" }, { "Send FX", "send" },
        { "Tremolo", "tremolo" }, { "Talkback", "talkback" },
        { "RTA", "analyzer" }, { "Meter", "meter" },
        { "Scope", "scope" }, { "Utility", "utility" }
    };

    for (const auto& item : quickFilters)
    {
        auto button = std::make_unique<juce::TextButton> (item.first);
        button->setLookAndFeel (&buttonLookAndFeel);
        button->setColour (juce::TextButton::buttonColourId, juce::Colour (0xff111820));
        button->setColour (juce::TextButton::buttonOnColourId, hl::colours::accentDim);
        button->setColour (juce::TextButton::textColourOffId, hl::colours::text);
        button->setTooltip (juce::String ("Filtrar plugins: ") + item.first);
        const juce::String query (item.second);
        button->onClick = [this, query] { searchBox.setText (query); };
        addAndMakeVisible (*button);
        liveFxButtons.push_back (std::move (button));
    }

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
    auto area = getLocalBounds().reduced (5);
    searchBox.setBounds (area.removeFromTop (25));
    area.removeFromTop (4);
    auto modes = area.removeFromTop (24);
    manufacturerModeButton.setBounds (modes.removeFromLeft (modes.getWidth() / 2).reduced (1));
    categoryModeButton.setBounds (modes.reduced (1));
    area.removeFromTop (3);

    statusLabel.setBounds (area.removeFromBottom (16));
    area.removeFromBottom (2);

    const int fxHeight = juce::jmin (194, juce::jmax (150, area.getHeight() / 3));
    auto fxArea = area.removeFromBottom (fxHeight);
    liveFxTitle.setBounds (fxArea.removeFromTop (21));
    fxArea.removeFromTop (2);
    const int gap = 3;
    const int buttonW = (fxArea.getWidth() - gap) / 2;
    const int buttonH = juce::jmax (18, (fxArea.getHeight() - 7 * 2) / 8);
    for (size_t i = 0; i < liveFxButtons.size(); ++i)
    {
        const int row = (int) i / 2;
        const int col = (int) i % 2;
        liveFxButtons[i]->setBounds (fxArea.getX() + col * (buttonW + gap),
                                     fxArea.getY() + row * (buttonH + 2),
                                     buttonW, buttonH);
    }
    area.removeFromBottom (3);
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
        return hl::T ("Ecualizadores y filtros");
    if (source.contains ("compress") || source.contains ("limiter") || source.contains ("gate")
        || source.contains ("dynamics") || source.contains ("expander") || source.contains ("distress"))
        return hl::T ("Dinámica");
    if (source.contains ("reverb") || source.contains ("room") || source.contains ("hall"))
        return hl::T ("Reverbs");
    if (source.contains ("delay") || source.contains ("echo"))
        return hl::T ("Delays");
    if (source.contains ("tune") || source.contains ("pitch") || source.contains ("vocal") || source.contains ("autotune"))
        return hl::T ("Afinación y voz");
    if (source.contains ("chorus") || source.contains ("flanger") || source.contains ("phaser")
        || source.contains ("modulation") || source.contains ("stereo"))
        return hl::T ("Modulación y estéreo");
    if (source.contains ("saturat") || source.contains ("distort") || source.contains ("fuzz")
        || source.contains ("drive") || source.contains ("exciter"))
        return hl::T ("Saturación y distorsión");
    if (source.contains ("meter") || source.contains ("analy") || source.contains ("utility"))
        return hl::T ("Medición y utilidades");
    if (d.category.isNotEmpty())
        return d.category;
    return hl::T ("Otros");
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
    g.setFont (juce::FontOptions (11.0f));
    const bool showCategory = groupByManufacturer && width >= 220;
    g.drawText (d.name, 20, 0, width - (showCategory ? 155 : 26), height,
                juce::Justification::centredLeft, true);
    if (showCategory)
    {
        g.setColour (hl::colours::textDim);
        g.setFont (juce::FontOptions (10.0f));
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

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
    setStatus (hl::T ("Buscando plugins nuevos..."));

    for (int i = 0; i < formatManager.getNumFormats() && ! threadShouldExit(); ++i)
    {
        auto* format = formatManager.getFormat (i);

        if (format->getName() != "VST3")
            continue;

        juce::PluginDirectoryScanner scanner (knownPlugins, *format,
                                              format->getDefaultLocationsToSearch(),
                                              true, deadMansFile, false);
        juce::String current;
        int count = 0;

        while (! threadShouldExit() && scanner.scanNextFile (true, current))
        {
            ++count;
            setStatus (hl::T ("Escaneando: ") + current);

            if (count % 20 == 0)
                saveList();
        }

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

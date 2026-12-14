#pragma once

#include "Common.h"
#include <atomic>
#include <functional>
#include <vector>

//==============================================================================
/**
    Biblioteca de plugins VST3. Se escanea sola en segundo plano al arrancar
    (solo mira los plugins nuevos o modificados) y recuerda el resultado.
*/
class PluginLibrary : private juce::Thread
{
public:
    PluginLibrary (juce::AudioPluginFormatManager& formats, const juce::File& dataDirectory);
    ~PluginLibrary() override;

    void startScan();
    bool isScanning() const noexcept             { return scanning.load(); }
    juce::String getStatus() const;
    juce::String getWavesSummary() const;
    juce::KnownPluginList& getList() noexcept    { return knownPlugins; }

private:
    void run() override;
    void setStatus (const juce::String&);
    void saveList();

    juce::AudioPluginFormatManager& formatManager;
    juce::KnownPluginList knownPlugins;
    juce::File listFile, deadMansFile, wavesReportFile;
    juce::String wavesSummary;

    std::atomic<bool> scanning { false };
    mutable juce::CriticalSection statusLock;
    juce::String status;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (PluginLibrary)
};

//==============================================================================
/** Lista con buscador para elegir un plugin de la biblioteca. */
class PluginLibraryPanel : public juce::Component,
                           private juce::ListBoxModel,
                           private juce::TextEditor::Listener,
                           private juce::KeyListener,
                           private juce::ChangeListener,
                           private juce::Timer
{
public:
    PluginLibraryPanel (PluginLibrary& library,
                        std::function<void (const juce::PluginDescription&)> onChosen);
    ~PluginLibraryPanel() override;

    void paint (juce::Graphics&) override;
    void resized() override;
    void visibilityChanged() override;

private:
    int getNumRows() override;
    void paintListBoxItem (int row, juce::Graphics&, int width, int height, bool selected) override;
    void listBoxItemClicked (int row, const juce::MouseEvent&) override;
    void listBoxItemDoubleClicked (int row, const juce::MouseEvent&) override;
    void returnKeyPressed (int row) override;
    juce::var getDragSourceDescription (const juce::SparseSet<int>& selectedRows) override;

    void textEditorTextChanged (juce::TextEditor&) override;
    void textEditorReturnKeyPressed (juce::TextEditor&) override;
    using juce::Component::keyPressed;
    bool keyPressed (const juce::KeyPress&, juce::Component*) override;
    void changeListenerCallback (juce::ChangeBroadcaster*) override;
    void timerCallback() override;

    void rebuildList();
    void choose (int row);
    juce::String getCategoryFor (const juce::PluginDescription& description) const;
    void setGroupingMode (bool byManufacturer);

    PluginLibrary& library;
    std::function<void (const juce::PluginDescription&)> onChosenCallback;

    juce::TextEditor searchBox;
    juce::TextButton manufacturerModeButton { "FABRICANTE" }, categoryModeButton { "CATEGORÍA" };
    juce::ListBox listBox;
    juce::Label statusLabel;
    std::vector<juce::PluginDescription> shown;
    struct DisplayRow { bool isHeader = false; juce::String title, groupKey; int pluginIndex = -1; };
    std::vector<DisplayRow> displayRows;
    juce::StringArray collapsedGroups;
    bool groupByManufacturer = true;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (PluginLibraryPanel)
};

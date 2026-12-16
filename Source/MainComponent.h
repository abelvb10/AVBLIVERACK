#pragma once

#include "AudioEngine.h"
#include "ChannelStrip.h"
#include "PluginLibrary.h"
#include "PluginWindow.h"
#include "RackGainPanel.h"
#include "RoutingMatrix.h"
#include "SetupPanel.h"
#include <array>
#include <deque>
#include <memory>
#include <vector>

//==============================================================================
class MainComponent : public juce::Component,
                      public juce::DragAndDropContainer,
                      public StripOwner,
                      private juce::ChangeListener,
                      private juce::Timer
{
public:
    MainComponent();
    ~MainComponent() override;

    void paint (juce::Graphics&) override;
    void resized() override;

private:
    enum class Page { overview, rack, show, patch, setup };

    // StripOwner
    void requestAddPlugin (int stripIndex, juce::Component* anchor) override;
    void requestOpenEditor (int stripIndex, int slotIndex) override;
    void requestRemovePlugin (int stripIndex, int slotIndex) override;
    void requestSelect (int stripIndex) override;
    void requestDropPlugin (int stripIndex, const juce::String& pluginIdentifier) override;

    void changeListenerCallback (juce::ChangeBroadcaster*) override;
    void timerCallback() override;

    // Interfaz
    void setPage (Page newPage);
    void rebuildLayerButtons();
    void showLayer (int layer);
    void showCustomLayer (int index);
    void createCustomLayerDialog();
    void moveCustomLayer (int index, int offset);
    void deleteCustomLayer (int index);
    void saveCustomLayersToXml (juce::XmlElement& root) const;
    void restoreCustomLayersFromXml (const juce::XmlElement& root);
    void rebuildStripComponents();
    void layoutStrips();
    void selectStrip (int stripIndex);
    void updateHeader();
    void updateStatus();

    // Canales
    void requestNumStrips (int newCount);
    void doSetNumStrips (int newCount);

    // Plugins
    void loadPluginInto (int stripIndex, const juce::PluginDescription& description);
    void closeWindowNow (juce::AudioPluginInstance* plugin);
    void closeWindowLater (juce::AudioPluginInstance* plugin);
    void closeWindowsOfStrip (int stripIndex);

    // Sesiones
    struct PendingPlugin
    {
        int strip = 0;
        std::unique_ptr<juce::XmlElement> xml;
    };

    std::unique_ptr<juce::XmlElement> createSessionXml();
    void saveSessionTo (const juce::File& file);
    void quickSave();
    void saveSessionAs();
    void openSessionDialog();
    void autosave();
    void loadSessionFrom (const juce::File& file);
    void applySessionXml (const juce::XmlElement& root);
    void newSession();
    void loadNextPending();
    void updateSetupInfo();
    void rebuildRackView();
    void showRackPlugin (int slotIndex);
    void releaseRackEditor();
    void layoutRackEditor();
    bool hasFloatingWindow (juce::AudioPluginInstance* plugin) const;
    void refreshSessionHistory();
    void addSessionToHistory (const juce::File& file);

    // Orden de declaracion = inverso al de destruccion: primero se destruyen las
    // ventanas (y sus editores), despues los plugins (dentro del motor) y por
    // ultimo el gestor de formatos.
    juce::AudioPluginFormatManager formatManager;
    juce::File dataDir, audioSettingsFile, autosaveFile;
    PluginLibrary library;
    AudioEngine engine;

    // Cabecera
    juce::Label headerName, headerInfo, statusLabel;
    juce::TextButton previousChannelButton { "◀" }, nextChannelButton { "▶" };
    juce::TextButton overviewTab, rackTab, showTab, patchTab, setupTab;

    // Capas (bancos de 16 canales)
    juce::Label layersTitle;
    std::vector<std::unique_ptr<juce::TextButton>> layerButtons;
    struct CustomLayer { juce::String name; std::vector<int> channels; };
    std::vector<CustomLayer> customLayers;
    std::vector<std::unique_ptr<juce::TextButton>> customLayerButtons;
    std::vector<std::unique_ptr<juce::TextButton>> customLayerUpButtons, customLayerDownButtons, customLayerDeleteButtons;
    juce::TextButton addCustomLayerButton { "+ CUSTOM" };
    int currentCustomLayer = -1;

    // Paginas
    juce::Component mixView, rackView, showView;
    juce::Label rackTitle, rackChainTitle, showTitle, sessionHistoryLabel;
    juce::TextButton showNewButton, showOpenButton, showSaveButton, showSaveAsButton;
    std::vector<std::unique_ptr<juce::TextButton>> rackPluginButtons;
    std::unique_ptr<juce::AudioProcessorEditor> rackEditor;
    juce::AudioPluginInstance* rackEditorPlugin = nullptr;
    int rackEditorSlot = -1;
    int rackEditorNativeW = 0, rackEditorNativeH = 0;
    std::array<int, hl::maxStrips> rackLastSlot {};       // ultimo plugin visto en cada canal
    juce::Viewport rackViewport;                          // si el plugin es mayor que el hueco, se desplaza
    juce::Component rackEditorHolder;
    juce::TextButton rackDetachButton;
    RackGainPanel rackInPanel  { engine, RackGainPanel::Kind::input };
    RackGainPanel rackOutPanel { engine, RackGainPanel::Kind::output };
    juce::StringArray sessionHistory;
    std::vector<std::unique_ptr<ChannelStripComponent>> stripComps;
    PluginLibraryPanel libraryPanel;
    RoutingPanel routingPanel;
    SetupPanel setupPanel;

    std::vector<std::unique_ptr<PluginWindow>> windows;

    std::deque<PendingPlugin> pending;
    juce::StringArray failedPlugins;
    int totalPending = 0;

    Page page = Page::overview;
    int currentLayer = 0;
    int selectedStrip = 0;
    int tick = 0;

    juce::File currentSessionFile;
    std::unique_ptr<juce::FileChooser> chooser;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (MainComponent)
};

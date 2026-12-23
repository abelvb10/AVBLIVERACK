#pragma once

#include "AudioEngine.h"
#include "ChannelStrip.h"
#include "MidiMapper.h"
#include "PluginLibrary.h"
#include "PluginWindow.h"
#include "RackGainPanel.h"
#include "RoutingMatrix.h"
#include "SetupPanel.h"
#include <array>
#include <deque>
#include <map>
#include <memory>
#include <vector>

//==============================================================================
class ParamTouchListener;

class MainComponent : public juce::Component,
                      private juce::ComponentListener,
                      public juce::DragAndDropContainer,
                      public StripOwner,
                      private juce::ChangeListener,
                      private MidiMapper::Listener,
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
    void layoutRackAll();
    void layoutRackEditor();
    void componentMovedOrResized (juce::Component&, bool wasMoved, bool wasResized) override;
    bool fitRackLayoutFor (int pluginWidth, int pluginHeight);
    void finishRackScaleProbe (int token);
    void showRackTooBig (const juce::String& pluginName, int w, int h);
    void setRackNotice (const juce::String& text);
    void clearRackNotice();
    bool hasFloatingWindow (juce::AudioPluginInstance* plugin) const;
    void refreshSessionHistory();
    void addSessionToHistory (const juce::File& file);

    // MIDI (controladores Akai y similares), asignacion al estilo Resolume
    void midiControl (const juce::String& controlId, float value01, bool isNote) override;
    void setMidiLearn (bool shouldLearn);
    std::vector<MidiLearnOverlay::Target> collectMidiTargets();
    bool handleMidiTargetClick (const juce::String& id, bool rightClick);
    void showMidiSlotMenu (const juce::String& slotId);
    void startParamLearn (const juce::String& slotId);
    bool resolveSlotId (const juce::String& slotId, int& stripIndex, int& slotIndex) const;
    void applySlotAction (int stripIndex, int slotIndex, const juce::String& action, float value01, bool isNote);
    bool queryMidiState (const juce::String& id) const;
    float currentNormalized (const juce::String& id) const;
    bool passesPickup (const juce::String& id, float value01);
    void updateMidiFeedback();
    void openMidiOutput (const juce::String& identifier);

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
    juce::TextButton midiButton { "MIDI" };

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
    // El editor de un plugin es una ventana nativa que JUCE no puede recortar: por eso NUNCA se deja
    // que se salga de su hueco. Si no cabe, se pasa al diseno compacto y, si aun asi no cabe, se avisa.
    struct RackAreas
    {
        juce::Rectangle<int> title, detach, list, inPanel, outPanel, editor;
    };

    struct RackKnownSize { int w = 0, h = 0; bool resizable = false; };

    RackAreas computeRackAreas (bool compact, bool expanded = false) const;

    bool rackCompact = false;                    // lista de plugins arriba y paneles de ganancia estrechos
    bool rackExpanded = false;                   // sin paneles de ganancia: todo el sitio para el plugin
    bool rackExpandedUser = false;               // el usuario ha pulsado AMPLIAR
    bool rackScalePending = false;               // se ha pedido al plugin que se dibuje mas pequeno y se esta comprobando
    float rackScaleValue = 1.0f;
    int rackBaseW = 0, rackBaseH = 0;            // tamano del plugin a escala 1
    int rackProbeToken = 0;
    std::map<juce::AudioPluginInstance*, juce::Point<int>> rackScaleFailed;    // plugins que no admiten reducirse
    juce::TextButton rackExpandButton, rackFullscreenButton;
    int rackTooBigSlot = -1, rackTooBigW = 0, rackTooBigH = 0;     // plugin que no cupo (se reintenta si se agranda la ventana)
    std::map<juce::AudioPluginInstance*, RackKnownSize> rackKnownSize;
    juce::Component rackEditorHolder;
    juce::Label rackNotice;
    juce::TextButton rackDetachButton;
    RackGainPanel rackInPanel  { engine, RackGainPanel::Kind::input };
    RackGainPanel rackOutPanel { engine, RackGainPanel::Kind::output };
    juce::StringArray sessionHistory;
    std::vector<std::unique_ptr<ChannelStripComponent>> stripComps;
    PluginLibraryPanel libraryPanel;
    RoutingPanel routingPanel;
    SetupPanel setupPanel;

    // MIDI
    MidiMapper midiMapper { *this };
    MidiLearnOverlay midiOverlay;
    juce::File midiMapFile, midiOutFile;
    juce::String midiHint;
    bool midiPickup = true;                                       // recogida de valor (soft takeover)
    std::map<juce::String, bool> midiPicked;
    std::map<juce::String, float> midiLastValue;
    std::map<juce::String, float> midiApplied;                    // valor en que dejo el control el ultimo mensaje MIDI
    juce::String midiNotice;
    juce::uint32 midiNoticeUntil = 0;
    juce::File midiSettingsFile;
    std::unique_ptr<juce::MidiOutput> midiOutput;                 // salida hacia el controlador (LEDs)
    std::map<juce::String, bool> midiLedState;                    // ultimo estado enviado a cada pad
    std::unique_ptr<ParamTouchListener> paramLearner;             // esperando que se toque un parametro del plugin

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

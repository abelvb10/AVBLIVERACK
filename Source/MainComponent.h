#pragma once

#include <juce_audio_utils/juce_audio_utils.h>
#include <functional>
#include <memory>
#include <vector>
#include "AudioEngine.h"

//==============================================================================
/** Ventana flotante que contiene la interfaz grafica de un plugin. */
class PluginWindow : public juce::DocumentWindow
{
public:
    PluginWindow (juce::AudioPluginInstance& p,
                  juce::AudioProcessorEditor* editor,
                  std::function<void()> onClose)
        : juce::DocumentWindow (p.getName(),
                                juce::Colours::darkgrey,
                                juce::DocumentWindow::closeButton),
          plugin (&p),
          closeCallback (std::move (onClose))
    {
        setUsingNativeTitleBar (true);
        setContentOwned (editor, true);
        setResizable (editor->isResizable(), false);
        centreWithSize (getWidth(), getHeight());
        setVisible (true);
        toFront (true);
    }

    void closeButtonPressed() override
    {
        if (closeCallback)
            closeCallback();
    }

    juce::AudioPluginInstance* plugin;

private:
    std::function<void()> closeCallback;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (PluginWindow)
};

//==============================================================================
class MainComponent : public juce::Component,
                      private juce::ListBoxModel,
                      private juce::ChangeListener,
                      private juce::Timer
{
public:
    MainComponent();
    ~MainComponent() override;

    void paint (juce::Graphics&) override;
    void resized() override;

private:
    // ListBoxModel
    int getNumRows() override;
    void paintListBoxItem (int row, juce::Graphics&, int width, int height, bool rowIsSelected) override;
    void listBoxItemDoubleClicked (int row, const juce::MouseEvent&) override;

    // ChangeListener (lista de plugins conocidos)
    void changeListenerCallback (juce::ChangeBroadcaster*) override;

    // Timer (medidores)
    void timerCallback() override;

    void showAudioSettings();
    void showPluginManager();
    void showAddPluginMenu();
    void loadPlugin (const juce::PluginDescription& description);
    void openEditor (int row);
    void closeWindowNow (juce::AudioPluginInstance* plugin);
    void closeWindowLater (juce::AudioPluginInstance* plugin);

    void drawMeter (juce::Graphics&, juce::Rectangle<int> area, float level, const juce::String& label);

    // Orden de declaracion = inverso al de destruccion: las ventanas (y sus
    // editores) se destruyen primero, despues los plugins (dentro del motor)
    // y por ultimo el gestor de formatos.
    juce::AudioPluginFormatManager formatManager;
    juce::KnownPluginList knownPlugins;
    AudioEngine engine;

    juce::File dataDir, pluginListFile, deadMansFile, audioSettingsFile;

    juce::TextButton audioButton, pluginsButton, addButton;
    juce::TextButton openButton, bypassButton, upButton, downButton, removeButton;
    juce::ListBox chainList;
    juce::Rectangle<int> meterArea;

    float inLevel = 0.0f, outLevel = 0.0f;

    std::vector<std::unique_ptr<PluginWindow>> windows;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (MainComponent)
};

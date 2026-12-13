#pragma once

#include "Common.h"
#include <functional>

/** Ventana flotante que contiene la interfaz grafica de un plugin. */
class PluginWindow : public juce::DocumentWindow
{
public:
    PluginWindow (const juce::String& title,
                  juce::AudioPluginInstance& p,
                  juce::AudioProcessorEditor* editor,
                  std::function<void()> onClose)
        : juce::DocumentWindow (title, juce::Colours::darkgrey, juce::DocumentWindow::closeButton),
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

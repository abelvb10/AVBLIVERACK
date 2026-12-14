#pragma once

#include "Common.h"
#include <functional>

/** Pestaña SETUP: audio, numero de canales, sesiones y plugins. */
class SetupPanel : public juce::Component
{
public:
    explicit SetupPanel (juce::AudioDeviceManager&);

    void paint (juce::Graphics&) override;
    void resized() override;

    void setInfo (const juce::String& sessionName, int numStrips);

    std::function<void (int)> onNumStrips;
    std::function<void()> onRescan, onNewSession, onOpenSession, onSaveSession, onSaveSessionAs;

private:
    juce::AudioDeviceManager& deviceManager;

    juce::AudioDeviceSelectorComponent selector;
    juce::Label wasapiModeLabel;
    juce::ComboBox wasapiModeBox;
    juce::Viewport selectorViewport;
    juce::TextButton allChannelsButton;

    juce::Label audioTitle, channelsTitle, sessionTitle, pluginsTitle;
    juce::Label channelsInfo, sessionInfo, pluginsInfo;
    juce::TextButton channelButtons[7];
    juce::TextButton rescanButton, newButton, openButton, saveButton, saveAsButton;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (SetupPanel)
};

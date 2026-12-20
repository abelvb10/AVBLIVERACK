#pragma once

#include "Common.h"
#include <functional>
#include <memory>
#include <vector>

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

    // MIDI (controladores Akai y similares)
    std::function<void (const juce::String&)> onMidiOutput;     // identificador de la salida para los LEDs ("" = ninguna)
    std::function<void()> onClearMidi;
    std::function<void (bool)> onMidiPickup;
    void setMidiPickup (bool enabled);
    void setMidiInfo (int numBindings);
    void setMidiActivity (const juce::String& text);
    void setMidiOutputSelection (const juce::String& identifier);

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

    void refreshMidiDevices();

    juce::Label midiTitle, midiInfo, midiActivity, midiOutLabel;
    std::vector<std::unique_ptr<juce::ToggleButton>> midiInputButtons;
    juce::Array<juce::MidiDeviceInfo> midiInputs, midiOutputs;
    juce::ComboBox midiOutBox;
    juce::TextButton midiRefreshButton, midiClearButton;
    juce::ToggleButton midiPickupButton;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (SetupPanel)
};

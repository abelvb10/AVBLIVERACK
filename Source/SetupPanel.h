#pragma once

#include "Common.h"
#include "MidiMappingManager.h"
#include <functional>

/** Pestaña SETUP: audio, numero de canales, sesiones y plugins. */
class SetupPanel : public juce::Component, private juce::Timer
{
public:
    SetupPanel (juce::AudioDeviceManager&, MidiMappingManager&);

    void paint (juce::Graphics&) override;
    void resized() override;

    void setInfo (const juce::String& sessionName, int numStrips);
    void timerCallback() override;

    std::function<void (int)> onNumStrips;
    std::function<void()> onRescan, onNewSession, onOpenSession, onSaveSession, onSaveSessionAs;

private:
    juce::AudioDeviceManager& deviceManager;
    MidiMappingManager& midiManager;
    int knownStripCount = 32;
    juce::ComboBox midiDeviceBox, midiTargetBox;
    juce::TextButton midiRefreshButton { "Actualizar" }, midiConnectButton { "Conectar" }, midiLearnButton { "MIDI LEARN" }, midiCancelButton { "Cancelar" }, midiRemoveButton { "Eliminar última" }, midiSaveButton { "Guardar perfil" }, midiLoadButton { "Cargar perfil" };
    juce::Label midiTitle, midiStatus;
    juce::TextEditor midiMappingsView;
    void refreshMidiDevices();
    void refreshMidiMappings();
    void rebuildMidiTargets();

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

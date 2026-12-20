#pragma once

#include "Common.h"
#include <functional>
#include <memory>
#include <vector>

/**
    Entrada MIDI independiente del hardware. Aprende mensajes Note/CC y los
    convierte en acciones normalizadas para que la interfaz pueda enlazarlos
    a controles sin depender del fabricante de la controladora.
*/
class MidiMappingManager final : private juce::MidiInputCallback,
                                 private juce::AsyncUpdater
{
public:
    struct Device
    {
        juce::String name;
        juce::String identifier;
    };

    struct Mapping
    {
        juce::String target;
        int messageType = 0; // 0 = CC, 1 = Note
        int channel = 1;
        int number = 0;
        bool toggle = false;
        float minimum = 0.0f;
        float maximum = 1.0f;
    };

    using ActionHandler = std::function<void (const juce::String&, float)>;

    MidiMappingManager() = default;
    ~MidiMappingManager() override;

    juce::StringArray getAvailableDeviceNames() const;
    juce::StringArray getAvailableDeviceIdentifiers() const;
    bool openDevice (const juce::String& identifier);
    void closeDevice();
    juce::String getOpenedDeviceName() const;
    bool isDeviceOpen() const noexcept { return input != nullptr; }

    void beginLearn (const juce::String& target);
    void cancelLearn();
    bool isLearning() const noexcept { return learning.load(); }
    juce::String getLearnTarget() const;
    juce::String getLastMessage() const;

    void setActionHandler (ActionHandler handler);
    std::vector<Mapping> getMappings() const;
    bool isDeviceOpen() const noexcept { return deviceOpen.load(); }
    void clearMappings();
    bool removeMapping (int index);
    void saveToXml (juce::XmlElement& parent) const;
    void restoreFromXml (const juce::XmlElement& parent);

private:
    void handleIncomingMidiMessage (juce::MidiInput*, const juce::MidiMessage&) override;
    void handleAsyncUpdate() override;
    void dispatchMessage (const juce::MidiMessage& message);

    std::unique_ptr<juce::MidiInput> input;
    std::vector<Mapping> mappings;
    ActionHandler actionHandler;
    mutable juce::CriticalSection lock;
    juce::Array<juce::MidiMessage> pendingMessages;
    juce::String openedName, learnTarget, lastMessage;
    std::atomic<bool> learning { false };
    std::atomic<bool> deviceOpen { false };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (MidiMappingManager)
};

#include "MidiMappingManager.h"
#include <algorithm>

MidiMappingManager::~MidiMappingManager()
{
    closeDevice();
    cancelPendingUpdate();
}

juce::StringArray MidiMappingManager::getAvailableDeviceNames() const
{
    juce::StringArray result;
    for (const auto& d : juce::MidiInput::getAvailableDevices())
        result.add (d.name);
    return result;
}

juce::StringArray MidiMappingManager::getAvailableDeviceIdentifiers() const
{
    juce::StringArray result;
    for (const auto& d : juce::MidiInput::getAvailableDevices())
        result.add (d.identifier);
    return result;
}

bool MidiMappingManager::openDevice (const juce::String& identifier)
{
    closeDevice();
    auto devices = juce::MidiInput::getAvailableDevices();
    for (const auto& d : devices)
        if (d.identifier == identifier)
        {
            input = juce::MidiInput::openDevice (identifier, this);
            if (input != nullptr)
            {
                input->start();
                { const juce::ScopedLock sl (lock); openedName = d.name; }
                deviceOpen.store (true);
                return true;
            }
            break;
        }
    return false;
}

void MidiMappingManager::closeDevice()
{
    if (input != nullptr)
    {
        input->stop();
        input.reset();
    }
    { const juce::ScopedLock sl (lock); openedName.clear(); }
    deviceOpen.store (false);
}

juce::String MidiMappingManager::getOpenedDeviceName() const
{
    const juce::ScopedLock sl (lock);
    return openedName;
}

void MidiMappingManager::beginLearn (const juce::String& target)
{
    const juce::ScopedLock sl (lock);
    learnTarget = target;
    learning.store (target.isNotEmpty());
}

void MidiMappingManager::cancelLearn()
{
    learning.store (false);
    const juce::ScopedLock sl (lock);
    learnTarget.clear();
}

juce::String MidiMappingManager::getLearnTarget() const
{
    const juce::ScopedLock sl (lock);
    return learnTarget;
}

juce::String MidiMappingManager::getLastMessage() const
{
    const juce::ScopedLock sl (lock);
    return lastMessage;
}

void MidiMappingManager::setActionHandler (ActionHandler handler)
{
    const juce::ScopedLock sl (lock);
    actionHandler = std::move (handler);
}

std::vector<MidiMappingManager::Mapping> MidiMappingManager::getMappings() const
{
    const juce::ScopedLock sl (lock);
    return mappings;
}

void MidiMappingManager::clearMappings()
{
    const juce::ScopedLock sl (lock);
    mappings.clear();
}

bool MidiMappingManager::removeMapping (int index)
{
    const juce::ScopedLock sl (lock);
    if (! juce::isPositiveAndBelow (index, (int) mappings.size()))
        return false;
    mappings.erase (mappings.begin() + index);
    return true;
}

void MidiMappingManager::saveToXml (juce::XmlElement& parent) const
{
    const juce::ScopedLock sl (lock);
    auto* root = parent.createNewChildElement ("MIDI_MAPPINGS");
    for (const auto& m : mappings)
    {
        auto* e = root->createNewChildElement ("MAP");
        e->setAttribute ("target", m.target);
        e->setAttribute ("type", m.messageType);
        e->setAttribute ("channel", m.channel);
        e->setAttribute ("number", m.number);
        e->setAttribute ("toggle", m.toggle);
        e->setAttribute ("minimum", (double) m.minimum);
        e->setAttribute ("maximum", (double) m.maximum);
    }
}

void MidiMappingManager::restoreFromXml (const juce::XmlElement& parent)
{
    const juce::ScopedLock sl (lock);
    mappings.clear();
    if (auto* root = parent.getChildByName ("MIDI_MAPPINGS"))
        for (auto* e : root->getChildWithTagNameIterator ("MAP"))
        {
            Mapping m;
            m.target = e->getStringAttribute ("target");
            m.messageType = e->getIntAttribute ("type");
            m.channel = juce::jlimit (1, 16, e->getIntAttribute ("channel", 1));
            m.number = juce::jlimit (0, 127, e->getIntAttribute ("number"));
            m.toggle = e->getBoolAttribute ("toggle", false);
            m.minimum = (float) e->getDoubleAttribute ("minimum", 0.0);
            m.maximum = (float) e->getDoubleAttribute ("maximum", 1.0);
            if (m.target.isNotEmpty() && (m.messageType == 0 || m.messageType == 1))
                mappings.push_back (std::move (m));
        }
}

void MidiMappingManager::handleIncomingMidiMessage (juce::MidiInput*, const juce::MidiMessage& message)
{
    if (! (message.isController() || message.isNoteOn() || message.isNoteOff()))
        return;
    {
        const juce::ScopedLock sl (lock);
        if (pendingMessages.size() >= 2048)
            pendingMessages.remove (0);
        pendingMessages.add (message);
    }
    triggerAsyncUpdate();
}

void MidiMappingManager::handleAsyncUpdate()
{
    juce::Array<juce::MidiMessage> batch;
    {
        const juce::ScopedLock sl (lock);
        batch.swapWith (pendingMessages);
    }
    for (const auto& message : batch)
        dispatchMessage (message);
}

void MidiMappingManager::dispatchMessage (const juce::MidiMessage& message)
{
    const bool isCC = message.isController();
    const int type = isCC ? 0 : 1;
    const int channel = message.getChannel();
    const int number = isCC ? message.getControllerNumber() : message.getNoteNumber();
    const float raw = isCC ? (float) message.getControllerValue() / 127.0f
                           : (message.isNoteOn() ? 1.0f : 0.0f);

    ActionHandler handler;
    std::vector<std::pair<juce::String, float>> actions;
    {
        const juce::ScopedLock sl (lock);
        lastMessage = (isCC ? "CC " : "NOTE ") + juce::String (number)
                    + " · CH " + juce::String (channel)
                    + " · VAL " + juce::String (juce::roundToInt (raw * 127.0f));

        if (learning.load() && (isCC || message.isNoteOn()))
        {
            learning.store (false);
            Mapping m;
            m.target = learnTarget;
            m.messageType = type;
            m.channel = channel;
            m.number = number;
            mappings.erase (std::remove_if (mappings.begin(), mappings.end(),
                [&m] (const Mapping& old) { return old.target == m.target; }), mappings.end());
            mappings.push_back (m);
            learnTarget.clear();
        }

        handler = actionHandler;
        for (const auto& m : mappings)
            if (m.messageType == type && m.channel == channel && m.number == number)
                actions.emplace_back (m.target, m.minimum + raw * (m.maximum - m.minimum));
    }

    if (handler != nullptr)
        for (const auto& action : actions)
            handler (action.first, action.second);
}

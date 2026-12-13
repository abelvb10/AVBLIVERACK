#include "AudioEngine.h"

AudioEngine::AudioEngine() = default;

AudioEngine::~AudioEngine()
{
    deviceManager.removeAudioCallback (this);
    deviceManager.closeAudioDevice();
}

void AudioEngine::initialiseAudio (const juce::File& settingsFile)
{
    std::unique_ptr<juce::XmlElement> saved;

    if (settingsFile.existsAsFile())
        saved = juce::XmlDocument::parse (settingsFile);

    // 2 entradas y 2 salidas por defecto; el usuario puede activar mas canales
    // desde el dialogo "Dispositivo de audio".
    deviceManager.initialise (2, 2, saved.get(), true);
    deviceManager.addAudioCallback (this);
}

void AudioEngine::saveAudioSettings (const juce::File& settingsFile)
{
    if (auto xml = deviceManager.createStateXml())
        xml->writeTo (settingsFile);
}

// ---------------------------------------------------------------------------
// Cadena de plugins

void AudioEngine::addPlugin (std::unique_ptr<juce::AudioPluginInstance> instance)
{
    if (instance == nullptr)
        return;

    const auto sr = sampleRate.load();
    const auto bs = blockSize.load();

    instance->enableAllBuses();
    instance->setPlayConfigDetails (2, 2, sr, bs);
    instance->prepareToPlay (sr, bs);

    auto slot = std::make_unique<Slot>();
    slot->name = instance->getName();
    slot->plugin = std::move (instance);

    const juce::CriticalSection::ScopedLockType sl (chainLock);
    chain.add (slot.release());
}

std::unique_ptr<juce::AudioPluginInstance> AudioEngine::removePlugin (int index)
{
    std::unique_ptr<Slot> slot;

    {
        const juce::CriticalSection::ScopedLockType sl (chainLock);

        if (! juce::isPositiveAndBelow (index, chain.size()))
            return nullptr;

        slot.reset (chain.removeAndReturn (index));
    }

    return std::move (slot->plugin);
}

void AudioEngine::moveSlot (int fromIndex, int toIndex)
{
    const juce::CriticalSection::ScopedLockType sl (chainLock);

    if (juce::isPositiveAndBelow (fromIndex, chain.size())
         && juce::isPositiveAndBelow (toIndex, chain.size()))
        chain.swap (fromIndex, toIndex);
}

juce::AudioPluginInstance* AudioEngine::getPlugin (int index) const
{
    if (juce::isPositiveAndBelow (index, chain.size()))
        return chain.getUnchecked (index)->plugin.get();

    return nullptr;
}

juce::String AudioEngine::getSlotName (int index) const
{
    if (juce::isPositiveAndBelow (index, chain.size()))
        return chain.getUnchecked (index)->name;

    return {};
}

bool AudioEngine::isBypassed (int index) const
{
    if (juce::isPositiveAndBelow (index, chain.size()))
        return chain.getUnchecked (index)->bypassed.load();

    return false;
}

void AudioEngine::setBypassed (int index, bool shouldBeBypassed)
{
    if (juce::isPositiveAndBelow (index, chain.size()))
        chain.getUnchecked (index)->bypassed.store (shouldBeBypassed);
}

// ---------------------------------------------------------------------------
// Audio

void AudioEngine::storePeak (std::atomic<float>& target, float value) noexcept
{
    auto current = target.load();

    while (value > current && ! target.compare_exchange_weak (current, value))
    {
    }
}

void AudioEngine::audioDeviceAboutToStart (juce::AudioIODevice* device)
{
    const auto sr = device->getCurrentSampleRate();
    const auto bs = device->getCurrentBufferSizeSamples();

    sampleRate.store (sr);
    blockSize.store (bs);

    const juce::CriticalSection::ScopedLockType sl (chainLock);

    scratch.setSize (2, bs);
    scratch.clear();

    for (auto* slot : chain)
    {
        slot->plugin->setPlayConfigDetails (2, 2, sr, bs);
        slot->plugin->prepareToPlay (sr, bs);
    }
}

void AudioEngine::audioDeviceStopped()
{
    const juce::CriticalSection::ScopedLockType sl (chainLock);

    for (auto* slot : chain)
        slot->plugin->releaseResources();
}

void AudioEngine::audioDeviceIOCallbackWithContext (const float* const* inputChannelData,
                                                    int numInputChannels,
                                                    float* const* outputChannelData,
                                                    int numOutputChannels,
                                                    int numSamples,
                                                    const juce::AudioIODeviceCallbackContext&)
{
    juce::ScopedNoDenormals noDenormals;

    // Silencio en todas las salidas; despues rellenamos las dos primeras.
    for (int ch = 0; ch < numOutputChannels; ++ch)
        if (outputChannelData[ch] != nullptr)
            juce::FloatVectorOperations::clear (outputChannelData[ch], numSamples);

    if (numSamples > scratch.getNumSamples())
        return;

    // Entradas 1-2 -> buffer de trabajo
    for (int ch = 0; ch < 2; ++ch)
    {
        auto* dst = scratch.getWritePointer (ch);

        if (ch < numInputChannels && inputChannelData[ch] != nullptr)
            juce::FloatVectorOperations::copy (dst, inputChannelData[ch], numSamples);
        else
            juce::FloatVectorOperations::clear (dst, numSamples);
    }

    juce::AudioBuffer<float> view (scratch.getArrayOfWritePointers(), 2, numSamples);

    storePeak (inputPeak, view.getMagnitude (0, numSamples));

    {
        // Si la interfaz esta modificando la cadena en este instante, el audio
        // pasa sin procesar durante ese instante en lugar de quedarse bloqueado.
        const juce::CriticalSection::ScopedTryLockType sl (chainLock);

        if (sl.isLocked())
        {
            juce::MidiBuffer midi;

            for (auto* slot : chain)
                if (! slot->bypassed.load())
                    slot->plugin->processBlock (view, midi);
        }
    }

    storePeak (outputPeak, view.getMagnitude (0, numSamples));

    // Buffer de trabajo -> salidas 1-2
    for (int ch = 0; ch < 2; ++ch)
        if (ch < numOutputChannels && outputChannelData[ch] != nullptr)
            juce::FloatVectorOperations::copy (outputChannelData[ch], view.getReadPointer (ch), numSamples);
}

#include "AudioEngine.h"

namespace
{
    void storePeak (std::atomic<float>& target, float value) noexcept
    {
        auto current = target.load();

        while (value > current && ! target.compare_exchange_weak (current, value))
        {
        }
    }

    bool getBit (const std::atomic<uint64_t>* words, int bit) noexcept
    {
        return ((words[bit >> 6].load() >> (bit & 63)) & 1u) != 0;
    }

    void setBit (std::atomic<uint64_t>* words, int bit, bool on) noexcept
    {
        const uint64_t mask = (uint64_t) 1 << (bit & 63);

        if (on)
            words[bit >> 6].fetch_or (mask);
        else
            words[bit >> 6].fetch_and (~mask);
    }

    float peakOf (const float* data, int numSamples) noexcept
    {
        auto range = juce::FloatVectorOperations::findMinAndMax (data, numSamples);
        return juce::jmax (std::abs (range.getStart()), std::abs (range.getEnd()));
    }
}

//==============================================================================
AudioEngine::AudioEngine()
{
    for (auto& s : strips)
        s = std::make_unique<Strip>();

    midi.ensureSize (2048);
    resetAll (64);
}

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

    // Se piden hasta 128 entradas y 128 salidas: JUCE abre todos los canales
    // que ofrezca el controlador (Dante Virtual Soundcard, MADI...).
    deviceManager.initialise (hl::maxDeviceChannels, hl::maxDeviceChannels, saved.get(), true);
    deviceManager.addAudioCallback (this);
}

void AudioEngine::saveAudioSettings (const juce::File& settingsFile)
{
    if (auto xml = deviceManager.createStateXml())
        xml->writeTo (settingsFile);
}

//==============================================================================
// Canales

void AudioEngine::resetStrip (int index)
{
    auto& st = getStrip (index);

    {
        const juce::ScopedLock sl (st.lock);
        st.slots.clear();
    }

    st.name = hl::T ("Canal ") + juce::String (index + 1);
    st.numChannels.store (1);
    st.inputSource[0].store (index < hl::maxDeviceChannels ? index : -1);
    st.inputSource[1].store (-1);

    for (auto& ch : st.outputMask)
        for (auto& w : ch)
            w.store (0);

    // Por defecto cada canal vuelve a la salida del mismo numero (insert 1:1).
    if (index < hl::maxDeviceChannels)
        setBit (st.outputMask[0], index, true);

    st.inputGain.store (1.0f);
    st.outputGain.store (1.0f);
    st.muted.store (false);
    st.lastGain = 1.0f;
    ++routingVersion;
}

void AudioEngine::resetAll (int numberOfStrips)
{
    numberOfStrips = juce::jlimit (1, hl::maxStrips, numberOfStrips);

    for (int i = 0; i < hl::maxStrips; ++i)
        resetStrip (i);

    numStrips.store (numberOfStrips);
    ++structureVersion;
    ++routingVersion;
}

void AudioEngine::setNumStrips (int newCount)
{
    newCount = juce::jlimit (1, hl::maxStrips, newCount);
    const int current = numStrips.load();

    if (newCount > current)
    {
        for (int i = current; i < newCount; ++i)
            resetStrip (i);

        numStrips.store (newCount);
    }
    else if (newCount < current)
    {
        numStrips.store (newCount);   // el hilo de audio deja de procesarlos

        for (int i = newCount; i < current; ++i)
            resetStrip (i);
    }

    ++structureVersion;
    ++routingVersion;
}

//==============================================================================
// Plugins

bool AudioEngine::configurePlugin (PluginSlot& slot, int stripChannels, double sr, int bs)
{
    auto& p = *slot.plugin;
    p.releaseResources();

    auto trySetLayout = [&p] (int chIn, int chOut, bool disableAux) -> bool
    {
        auto layout = p.getBusesLayout();

        if (p.getBusCount (true) > 0)
            layout.getChannelSet (true, 0) = juce::AudioChannelSet::canonicalChannelSet (chIn);

        if (p.getBusCount (false) > 0)
            layout.getChannelSet (false, 0) = juce::AudioChannelSet::canonicalChannelSet (chOut);

        if (disableAux)
        {
            for (int i = 1; i < p.getBusCount (true); ++i)
                layout.getChannelSet (true, i) = juce::AudioChannelSet::disabled();

            for (int i = 1; i < p.getBusCount (false); ++i)
                layout.getChannelSet (false, i) = juce::AudioChannelSet::disabled();
        }

        return p.checkBusesLayoutSupported (layout) && p.setBusesLayout (layout);
    };

    auto trySet = [&] (int chIn, int chOut) -> bool
    {
        return trySetLayout (chIn, chOut, true) || trySetLayout (chIn, chOut, false);
    };

    slot.monoViaStereo = false;

    if (! trySet (stripChannels, stripChannels))
    {
        if (stripChannels == 1 && trySet (2, 2))
            slot.monoViaStereo = true;
        else
            return false;
    }

    slot.processChannels = juce::jmax (1, p.getTotalNumInputChannels(), p.getTotalNumOutputChannels());

    if (slot.processChannels > hl::maxWorkChannels)
        return false;

    p.setRateAndBufferSizeDetails (sr, bs);
    p.prepareToPlay (sr, bs);
    return true;
}

bool AudioEngine::addPlugin (int stripIndex, std::unique_ptr<juce::AudioPluginInstance> instance, juce::String& error)
{
    if (instance == nullptr || ! juce::isPositiveAndBelow (stripIndex, hl::maxStrips))
        return false;

    auto& st = getStrip (stripIndex);

    if (st.slots.size() >= hl::maxSlotsPerStrip)
    {
        error = hl::T ("El canal ya tiene el maximo de plugins.");
        return false;
    }

    auto slot = std::make_unique<PluginSlot>();
    slot->name = instance->getName();
    slot->plugin = std::move (instance);

    if (! configurePlugin (*slot, st.numChannels.load(), sampleRate.load(), blockSize.load()))
    {
        error = hl::T ("El plugin no admite la configuracion de canales de este canal (mono/estereo).");
        return false;
    }

    const juce::ScopedLock sl (st.lock);
    st.slots.add (slot.release());
    return true;
}

std::unique_ptr<juce::AudioPluginInstance> AudioEngine::removePlugin (int stripIndex, int slotIndex)
{
    auto& st = getStrip (stripIndex);
    std::unique_ptr<PluginSlot> slot;

    {
        const juce::ScopedLock sl (st.lock);

        if (! juce::isPositiveAndBelow (slotIndex, st.slots.size()))
            return nullptr;

        slot.reset (st.slots.removeAndReturn (slotIndex));
    }

    return std::move (slot->plugin);
}

void AudioEngine::moveSlot (int stripIndex, int slotIndex, int newIndex)
{
    auto& st = getStrip (stripIndex);
    const juce::ScopedLock sl (st.lock);

    if (juce::isPositiveAndBelow (slotIndex, st.slots.size())
         && juce::isPositiveAndBelow (newIndex, st.slots.size()))
        st.slots.move (slotIndex, newIndex);
}

void AudioEngine::setBypassed (int stripIndex, int slotIndex, bool shouldBeBypassed)
{
    auto& st = getStrip (stripIndex);

    if (juce::isPositiveAndBelow (slotIndex, st.slots.size()))
        st.slots.getUnchecked (slotIndex)->bypassed.store (shouldBeBypassed);
}

//==============================================================================
// Routing

void AudioEngine::setStripChannels (int stripIndex, int newNumChannels)
{
    newNumChannels = juce::jlimit (1, 2, newNumChannels);
    auto& st = getStrip (stripIndex);

    if (st.numChannels.load() == newNumChannels)
        return;

    {
        const juce::ScopedLock sl (st.lock);
        st.numChannels.store (newNumChannels);

        if (newNumChannels == 2)
        {
            const int src = st.inputSource[0].load();
            st.inputSource[1].store (src >= 0 && src + 1 < hl::maxDeviceChannels ? src + 1 : -1);

            for (auto& w : st.outputMask[1])
                w.store (0);

            for (int o = 0; o + 1 < hl::maxDeviceChannels; ++o)
                if (getBit (st.outputMask[0], o))
                    setBit (st.outputMask[1], o + 1, true);
        }
        else
        {
            st.inputSource[1].store (-1);

            for (auto& w : st.outputMask[1])
                w.store (0);
        }

        for (auto* slot : st.slots)
            if (! configurePlugin (*slot, newNumChannels, sampleRate.load(), blockSize.load()))
                slot->bypassed.store (true);
    }

    ++structureVersion;
    ++routingVersion;
}

void AudioEngine::setInputSource (int stripIndex, int channel, int deviceChannel)
{
    if (deviceChannel >= hl::maxDeviceChannels)
        deviceChannel = -1;

    getStrip (stripIndex).inputSource[juce::jlimit (0, 1, channel)].store (juce::jmax (-1, deviceChannel));
    ++routingVersion;
}

bool AudioEngine::isOutputRouted (int stripIndex, int channel, int outputChannel) const noexcept
{
    if (! juce::isPositiveAndBelow (outputChannel, hl::maxDeviceChannels))
        return false;

    return getBit (getStrip (stripIndex).outputMask[juce::jlimit (0, 1, channel)], outputChannel);
}

void AudioEngine::setOutputRouted (int stripIndex, int channel, int outputChannel, bool shouldBeRouted)
{
    if (! juce::isPositiveAndBelow (outputChannel, hl::maxDeviceChannels))
        return;

    setBit (getStrip (stripIndex).outputMask[juce::jlimit (0, 1, channel)], outputChannel, shouldBeRouted);
    ++routingVersion;
}

void AudioEngine::clearOutputs (int stripIndex, int channel)
{
    for (auto& w : getStrip (stripIndex).outputMask[juce::jlimit (0, 1, channel)])
        w.store (0);

    ++routingVersion;
}

int AudioEngine::getHighestRoutedOutput (int stripIndex, int channel) const noexcept
{
    for (int o = hl::maxDeviceChannels - 1; o >= 0; --o)
        if (isOutputRouted (stripIndex, channel, o))
            return o;

    return -1;
}

float AudioEngine::takeInPeak (int stripIndex, int channel) noexcept
{
    return getStrip (stripIndex).inPeak[juce::jlimit (0, 1, channel)].exchange (0.0f);
}

float AudioEngine::takeOutPeak (int stripIndex, int channel) noexcept
{
    return getStrip (stripIndex).outPeak[juce::jlimit (0, 1, channel)].exchange (0.0f);
}

//==============================================================================
// Sesion

std::unique_ptr<juce::XmlElement> AudioEngine::createStripsXml()
{
    auto root = std::make_unique<juce::XmlElement> ("CANALES");

    for (int s = 0; s < getNumStrips(); ++s)
    {
        auto& st = getStrip (s);
        auto* e = root->createNewChildElement ("CANAL");

        e->setAttribute ("nombre", st.name);
        e->setAttribute ("canales", st.numChannels.load());
        e->setAttribute ("ganancia", (double) st.outputGain.load());
        e->setAttribute ("gananciaEntrada", (double) st.inputGain.load());
        e->setAttribute ("mute", st.muted.load());
        e->setAttribute ("in0", st.inputSource[0].load());
        e->setAttribute ("in1", st.inputSource[1].load());

        for (int ch = 0; ch < 2; ++ch)
            for (int w = 0; w < 2; ++w)
                e->setAttribute ("out" + juce::String (ch) + (w == 0 ? "a" : "b"),
                                 juce::String::toHexString ((juce::int64) st.outputMask[ch][w].load()));

        for (auto* slot : st.slots)
        {
            auto* x = e->createNewChildElement ("SLOT");
            x->setAttribute ("bypass", slot->bypassed.load());

            if (auto description = slot->plugin->getPluginDescription().createXml())
                x->addChildElement (description.release());

            juce::MemoryBlock state;
            slot->plugin->getStateInformation (state);
            x->setAttribute ("estado", state.toBase64Encoding());
        }
    }

    return root;
}

void AudioEngine::restoreStripSettings (int stripIndex, const juce::XmlElement& xml)
{
    auto& st = getStrip (stripIndex);

    st.name = xml.getStringAttribute ("nombre", st.name);
    st.numChannels.store (juce::jlimit (1, 2, xml.getIntAttribute ("canales", 1)));
    st.outputGain.store ((float) xml.getDoubleAttribute ("ganancia", 1.0));
    st.inputGain.store ((float) xml.getDoubleAttribute ("gananciaEntrada", 1.0));
    st.lastGain = st.outputGain.load();
    st.muted.store (xml.getBoolAttribute ("mute", false));

    for (int ch = 0; ch < 2; ++ch)
    {
        const int src = xml.getIntAttribute ("in" + juce::String (ch), -1);
        st.inputSource[ch].store (src < hl::maxDeviceChannels ? juce::jmax (-1, src) : -1);

        for (int w = 0; w < 2; ++w)
            st.outputMask[ch][w].store ((uint64_t) xml.getStringAttribute ("out" + juce::String (ch) + (w == 0 ? "a" : "b"), "0")
                                                    .getHexValue64());
    }

    ++structureVersion;
    ++routingVersion;
}

//==============================================================================
// Audio

void AudioEngine::audioDeviceAboutToStart (juce::AudioIODevice* device)
{
    prepare (device->getCurrentSampleRate(),
             device->getCurrentBufferSizeSamples(),
             device->getActiveInputChannels().countNumberOfSetBits(),
             device->getActiveOutputChannels().countNumberOfSetBits());
}

void AudioEngine::prepare (double sr, int bs, int numInputs, int numOutputs)
{
    sampleRate.store (sr);
    blockSize.store (bs);
    numDeviceIns.store (numInputs);
    numDeviceOuts.store (numOutputs);

    work.setSize (hl::maxWorkChannels, juce::jmax (bs, 4096));
    work.clear();

    for (auto& s : strips)
    {
        const juce::ScopedLock sl (s->lock);

        for (auto* slot : s->slots)
            if (! configurePlugin (*slot, s->numChannels.load(), sr, bs))
                slot->bypassed.store (true);
    }

    ++structureVersion;
}

void AudioEngine::audioDeviceStopped()
{
    numDeviceIns.store (0);
    numDeviceOuts.store (0);

    for (auto& s : strips)
    {
        const juce::ScopedLock sl (s->lock);

        for (auto* slot : s->slots)
            slot->plugin->releaseResources();
    }
}

void AudioEngine::processSlot (PluginSlot& slot, int stripChannels, float* const* w, int numSamples)
{
    const int pc = slot.processChannels;

    for (int c = stripChannels; c < pc; ++c)
    {
        if (slot.monoViaStereo && c == 1)
            juce::FloatVectorOperations::copy (w[1], w[0], numSamples);
        else
            juce::FloatVectorOperations::clear (w[c], numSamples);
    }

    juce::AudioBuffer<float> view (const_cast<float**> (w), pc, numSamples);
    midi.clear();
    slot.plugin->processBlock (view, midi);

    if (slot.monoViaStereo)
    {
        juce::FloatVectorOperations::add (w[0], w[1], numSamples);
        juce::FloatVectorOperations::multiply (w[0], 0.5f, numSamples);
    }
}

void AudioEngine::audioDeviceIOCallbackWithContext (const float* const* in,
                                                    int numIn,
                                                    float* const* out,
                                                    int numOut,
                                                    int numSamples,
                                                    const juce::AudioIODeviceCallbackContext&)
{
    juce::ScopedNoDenormals noDenormals;

    for (int ch = 0; ch < numOut; ++ch)
        if (out[ch] != nullptr)
            juce::FloatVectorOperations::clear (out[ch], numSamples);

    if (numSamples > work.getNumSamples())
        return;

    float* const* w = work.getArrayOfWritePointers();
    const int active = numStrips.load();
    const int outLimit = juce::jmin (numOut, hl::maxDeviceChannels);

    for (int s = 0; s < active; ++s)
    {
        auto& st = *strips[(size_t) s];
        const int nc = st.numChannels.load();

        // 1) Entrada de la interfaz -> buffer de trabajo
        for (int c = 0; c < nc; ++c)
        {
            const int src = st.inputSource[c].load();

            if (src >= 0 && src < numIn && in[src] != nullptr)
                juce::FloatVectorOperations::copy (w[c], in[src], numSamples);
            else
                juce::FloatVectorOperations::clear (w[c], numSamples);

            const float preGain = st.inputGain.load();
            if (! juce::exactlyEqual (preGain, 1.0f))
                juce::FloatVectorOperations::multiply (w[c], preGain, numSamples);
            storePeak (st.inPeak[c], peakOf (w[c], numSamples));
        }

        // 2) Cadena de plugins. Si la interfaz la esta modificando en este
        //    instante, el audio pasa sin procesar en lugar de bloquearse.
        {
            const juce::CriticalSection::ScopedTryLockType sl (st.lock);

            if (sl.isLocked())
                for (auto* slot : st.slots)
                    if (! slot->bypassed.load())
                        processSlot (*slot, nc, w, numSamples);
        }

        // 3) Fader y mute (con rampa para evitar clics)
        const float target = st.muted.load() ? 0.0f : st.outputGain.load();

        if (! juce::exactlyEqual (target, 1.0f) || ! juce::exactlyEqual (st.lastGain, 1.0f))
        {
            juce::AudioBuffer<float> view (w, nc, numSamples);

            for (int c = 0; c < nc; ++c)
                view.applyGainRamp (c, 0, numSamples, st.lastGain, target);
        }

        st.lastGain = target;

        // 4) Medidores y salida a la interfaz segun el routing
        for (int c = 0; c < nc; ++c)
        {
            storePeak (st.outPeak[c], peakOf (w[c], numSamples));

            for (int o = 0; o < outLimit; ++o)
                if (out[o] != nullptr && getBit (st.outputMask[c], o))
                    juce::FloatVectorOperations::add (out[o], w[c], numSamples);
        }
    }
}

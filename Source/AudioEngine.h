#pragma once

#include "Common.h"
#include <array>
#include <atomic>
#include <cstdint>
#include <memory>

//==============================================================================
/** Un plugin dentro de la cadena de un canal. */
struct PluginSlot
{
    std::unique_ptr<juce::AudioPluginInstance> plugin;
    std::atomic<bool> bypassed { false };
    bool monoViaStereo = false;     // el plugin solo admite estereo y el canal es mono
    int processChannels = 2;        // canales que necesita el buffer de este plugin
    juce::String name;
};

//==============================================================================
/** Un canal (strip): entrada(s), cadena de plugins, fader y salida(s). */
struct Strip
{
    Strip()
    {
        for (auto& s : inputSource) s.store (-1);
        for (auto& ch : outputMask) for (auto& w : ch) w.store (0);
        for (auto& p : inPeak)  p.store (0.0f);
        for (auto& p : outPeak) p.store (0.0f);
    }

    juce::String name;                           // solo hilo de interfaz
    std::atomic<int> numChannels { 1 };          // 1 = mono, 2 = estereo
    std::atomic<int> inputSource[2];             // canal de la interfaz (-1 = ninguno)
    std::atomic<uint64_t> outputMask[2][2];      // [canal][palabra de 64 bits]: salidas activas
    std::atomic<float> inputGain { 1.0f };
    std::atomic<float> outputGain { 1.0f };
    std::atomic<bool> muted { false };
    std::atomic<float> inPeak[2];
    std::atomic<float> outPeak[2];

    juce::CriticalSection lock;                  // protege "slots"
    juce::OwnedArray<PluginSlot> slots;          // solo se modifica desde el hilo de interfaz
    float lastGain = 1.0f;                       // solo hilo de audio
};

//==============================================================================
/**
    Motor de audio: hasta 128 canales, cada uno con su cadena de plugins,
    fader y routing libre entre las entradas/salidas de la interfaz.

    Entrada de la interfaz -> canal -> cadena de plugins -> fader -> salidas.
*/
class AudioEngine : public juce::AudioIODeviceCallback
{
public:
    AudioEngine();
    ~AudioEngine() override;

    // ---- Dispositivo de audio ----
    juce::AudioDeviceManager deviceManager;

    void initialiseAudio (const juce::File& settingsFile);
    void saveAudioSettings (const juce::File& settingsFile);

    // ---- Canales (solo desde el hilo de interfaz) ----
    int getNumStrips() const noexcept                 { return numStrips.load(); }
    void setNumStrips (int newCount);
    void resetAll (int numberOfStrips);
    void resetStrip (int index);

    Strip& getStrip (int index) noexcept              { return *strips[(size_t) index]; }
    const Strip& getStrip (int index) const noexcept  { return *strips[(size_t) index]; }

    // ---- Plugins ----
    bool addPlugin (int stripIndex, std::unique_ptr<juce::AudioPluginInstance> instance, juce::String& error);
    std::unique_ptr<juce::AudioPluginInstance> removePlugin (int stripIndex, int slotIndex);
    void moveSlot (int stripIndex, int slotIndex, int newIndex);
    void setBypassed (int stripIndex, int slotIndex, bool shouldBeBypassed);

    // ---- Routing ----
    void setStripChannels (int stripIndex, int newNumChannels);
    void setInputSource (int stripIndex, int channel, int deviceChannel);
    bool isOutputRouted (int stripIndex, int channel, int outputChannel) const noexcept;
    void setOutputRouted (int stripIndex, int channel, int outputChannel, bool shouldBeRouted);
    void clearOutputs (int stripIndex, int channel);
    int getHighestRoutedOutput (int stripIndex, int channel) const noexcept;

    /** Se incrementa con cada cambio de routing / ganancia / nombre. */
    uint32_t getRoutingVersion() const noexcept       { return routingVersion.load(); }
    /** Se incrementa cuando cambia el numero de canales o su modo mono/estereo. */
    uint32_t getStructureVersion() const noexcept     { return structureVersion.load(); }
    void touchRouting() noexcept                      { ++routingVersion; }

    // ---- Sesion ----
    std::unique_ptr<juce::XmlElement> createStripsXml();
    void restoreStripSettings (int stripIndex, const juce::XmlElement& xml);

    // ---- Datos para la interfaz ----
    double getSampleRate() const noexcept             { return sampleRate.load(); }
    int getBlockSize() const noexcept                 { return blockSize.load(); }
    int getNumDeviceInputs() const noexcept           { return numDeviceIns.load(); }
    int getNumDeviceOutputs() const noexcept          { return numDeviceOuts.load(); }
    float takeInPeak (int stripIndex, int channel) noexcept;
    float takeOutPeak (int stripIndex, int channel) noexcept;

    /** Prepara el motor (lo llama el dispositivo al arrancar; tambien sirve para pruebas). */
    void prepare (double newSampleRate, int newBlockSize, int numInputs, int numOutputs);

    // ---- AudioIODeviceCallback ----
    void audioDeviceAboutToStart (juce::AudioIODevice* device) override;
    void audioDeviceStopped() override;
    void audioDeviceIOCallbackWithContext (const float* const* inputChannelData,
                                           int numInputChannels,
                                           float* const* outputChannelData,
                                           int numOutputChannels,
                                           int numSamples,
                                           const juce::AudioIODeviceCallbackContext& context) override;

private:
    bool configurePlugin (PluginSlot& slot, int stripChannels, double sr, int bs);
    void processSlot (PluginSlot& slot, int stripChannels, float* const* work, int numSamples);

    std::array<std::unique_ptr<Strip>, (size_t) hl::maxStrips> strips;
    std::atomic<int> numStrips { 0 };

    juce::AudioBuffer<float> work;
    juce::MidiBuffer midi;

    std::atomic<double> sampleRate { 44100.0 };
    std::atomic<int> blockSize { 512 };
    std::atomic<int> numDeviceIns { 0 };
    std::atomic<int> numDeviceOuts { 0 };
    std::atomic<uint32_t> routingVersion { 1 };
    std::atomic<uint32_t> structureVersion { 1 };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (AudioEngine)
};

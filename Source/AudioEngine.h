#pragma once

#include <juce_audio_utils/juce_audio_utils.h>
#include <atomic>

/**
    Motor de audio: recibe el audio de la interfaz (ASIO/WASAPI...), lo pasa por
    una cadena de plugins en serie y lo devuelve a la salida.

    Version 0.1: un unico canal estereo (entradas 1-2 -> salidas 1-2).
    El resto de canales de la interfaz se silencian.
*/
class AudioEngine : public juce::AudioIODeviceCallback
{
public:
    struct Slot
    {
        std::unique_ptr<juce::AudioPluginInstance> plugin;
        std::atomic<bool> bypassed { false };
        juce::String name;
    };

    AudioEngine();
    ~AudioEngine() override;

    // ---- Dispositivo de audio ----
    juce::AudioDeviceManager deviceManager;

    void initialiseAudio (const juce::File& settingsFile);
    void saveAudioSettings (const juce::File& settingsFile);

    // ---- Cadena de plugins (solo desde el hilo de la interfaz) ----
    void addPlugin (std::unique_ptr<juce::AudioPluginInstance> instance);
    std::unique_ptr<juce::AudioPluginInstance> removePlugin (int index);
    void moveSlot (int fromIndex, int toIndex);

    int getNumSlots() const noexcept                  { return chain.size(); }
    juce::AudioPluginInstance* getPlugin (int index) const;
    juce::String getSlotName (int index) const;
    bool isBypassed (int index) const;
    void setBypassed (int index, bool shouldBeBypassed);

    // ---- Datos para la interfaz ----
    double getSampleRate() const noexcept             { return sampleRate.load(); }
    int getBlockSize() const noexcept                 { return blockSize.load(); }
    float takeInputPeak() noexcept                    { return inputPeak.exchange (0.0f); }
    float takeOutputPeak() noexcept                   { return outputPeak.exchange (0.0f); }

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
    static void storePeak (std::atomic<float>& target, float value) noexcept;

    juce::CriticalSection chainLock;
    juce::OwnedArray<Slot> chain;
    juce::AudioBuffer<float> scratch;

    std::atomic<double> sampleRate { 44100.0 };
    std::atomic<int> blockSize { 512 };
    std::atomic<float> inputPeak { 0.0f };
    std::atomic<float> outputPeak { 0.0f };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (AudioEngine)
};

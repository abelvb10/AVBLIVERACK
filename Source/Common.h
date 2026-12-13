#pragma once

#include <juce_audio_utils/juce_audio_utils.h>

namespace hl
{
    // Limites del programa.
    constexpr int maxStrips         = 128;   // canales (strips) como maximo
    constexpr int maxDeviceChannels = 128;   // entradas / salidas de la interfaz que se pueden rutear
    constexpr int maxSlotsPerStrip  = 10;    // plugins por canal
    constexpr int maxWorkChannels   = 8;     // canales internos de trabajo por plugin

    // Texto con acentos y enyes: los literales del codigo fuente estan en UTF-8.
    inline juce::String T (const char* utf8Text)
    {
        return juce::String::fromUTF8 (utf8Text);
    }

    constexpr int stripsPerLayer = 16;       // canales visibles a la vez (una "capa")

    namespace colours
    {
        const juce::Colour background   { 0xff0c0d0f };
        const juce::Colour panel        { 0xff141619 };
        const juce::Colour strip        { 0xff1a1c20 };
        const juce::Colour stripAlt     { 0xff15171a };
        const juce::Colour header       { 0xff23262b };
        const juce::Colour outline      { 0xff3a4047 };
        const juce::Colour text         { 0xffd5dae0 };
        const juce::Colour textDim      { 0xff7d858e };
        const juce::Colour accent       { 0xff2f86e0 };   // azul de seleccion / pestañas
        const juce::Colour accentDim    { 0xff1f4f85 };
        const juce::Colour slot         { 0xff3a8ee6 };   // plugin cargado
        const juce::Colour slotBypass   { 0xff2b3947 };   // plugin en bypass
        const juce::Colour warning      { 0xffe0a030 };
        const juce::Colour danger       { 0xffd9534f };
    }
}

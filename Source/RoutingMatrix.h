#pragma once

#include "AudioEngine.h"
#include <functional>
#include <vector>

//==============================================================================
/** Viewport que avisa cuando se desplaza (para mantener fijas las cabeceras). */
class PinnedViewport : public juce::Viewport
{
public:
    std::function<void()> onScroll;

    void visibleAreaChanged (const juce::Rectangle<int>&) override
    {
        if (onScroll)
            onScroll();
    }
};

//==============================================================================
/**
    Matriz de routing. Las filas son los canales del programa y las columnas
    los canales de la interfaz (entradas o salidas).

    - Modo "entradas": cada fila admite una sola entrada.
    - Modo "salidas": cada fila puede ir a varias salidas.
*/
class RoutingMatrixComponent : public juce::Component,
                               private juce::Timer
{
public:
    enum class Mode { inputs, outputs };

    RoutingMatrixComponent (AudioEngine&, Mode, PinnedViewport&);

    void paint (juce::Graphics&) override;
    void mouseMove (const juce::MouseEvent&) override;
    void mouseExit (const juce::MouseEvent&) override;
    void mouseDown (const juce::MouseEvent&) override;

private:
    struct Row { int strip; int channel; };

    static constexpr int cell = 22;
    static constexpr int rowLabelWidth = 170;
    static constexpr int headerHeight = 26;

    void timerCallback() override;
    void rebuild();
    bool cellAt (juce::Point<int>, int& row, int& col) const;
    bool isOn (int row, int col) const;
    juce::String rowLabel (int row) const;

    AudioEngine& engine;
    const Mode mode;
    PinnedViewport& viewport;

    std::vector<Row> rows;
    int numCols = 2;
    int hoverRow = -1, hoverCol = -1;
    uint32_t seenStructure = 0, seenRouting = 0;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (RoutingMatrixComponent)
};

//==============================================================================
/** Panel con las dos matrices en pestañas (entradas y salidas). */
class RoutingPanel : public juce::Component
{
public:
    explicit RoutingPanel (AudioEngine&);
    ~RoutingPanel() override;

    void resized() override;

private:
    PinnedViewport inputsViewport, outputsViewport;
    juce::TabbedComponent tabs { juce::TabbedButtonBar::TabsAtTop };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (RoutingPanel)
};

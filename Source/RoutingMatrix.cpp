#include "RoutingMatrix.h"

//==============================================================================
RoutingMatrixComponent::RoutingMatrixComponent (AudioEngine& e, Mode m, PinnedViewport& vp)
    : engine (e), mode (m), viewport (vp)
{
    rebuild();
    startTimerHz (8);
}

void RoutingMatrixComponent::rebuild()
{
    rows.clear();

    int highest = 1;

    for (int s = 0; s < engine.getNumStrips(); ++s)
    {
        const int nc = engine.getStrip (s).numChannels.load();

        for (int c = 0; c < nc; ++c)
        {
            rows.push_back ({ s, c });

            if (mode == Mode::inputs)
                highest = juce::jmax (highest, engine.getStrip (s).inputSource[c].load());
            else
                highest = juce::jmax (highest, engine.getHighestRoutedOutput (s, c));
        }
    }

    const int device = mode == Mode::inputs ? engine.getNumDeviceInputs() : engine.getNumDeviceOutputs();
    numCols = juce::jlimit (2, hl::maxDeviceChannels, juce::jmax (device, highest + 1));

    setSize (rowLabelWidth + numCols * cell + 4, headerHeight + (int) rows.size() * cell + 4);

    seenStructure = engine.getStructureVersion();
    seenRouting = engine.getRoutingVersion();
    repaint();
}

void RoutingMatrixComponent::timerCallback()
{
    if (! isShowing())
        return;

    if (seenStructure != engine.getStructureVersion())
        rebuild();
    else if (seenRouting != engine.getRoutingVersion())
    {
        seenRouting = engine.getRoutingVersion();
        repaint();
    }
}

juce::String RoutingMatrixComponent::rowLabel (int row) const
{
    const auto& r = rows[(size_t) row];
    const auto& st = engine.getStrip (r.strip);
    const bool stereo = st.numChannels.load() == 2;

    return juce::String (r.strip + 1) + "  " + st.name + (stereo ? (r.channel == 0 ? "  (L)" : "  (R)") : "");
}

bool RoutingMatrixComponent::isOn (int row, int col) const
{
    const auto& r = rows[(size_t) row];

    if (mode == Mode::inputs)
        return engine.getStrip (r.strip).inputSource[r.channel].load() == col;

    return engine.isOutputRouted (r.strip, r.channel, col);
}

bool RoutingMatrixComponent::cellAt (juce::Point<int> p, int& row, int& col) const
{
    const auto view = viewport.getViewArea();

    if (p.x < view.getX() + rowLabelWidth || p.y < view.getY() + headerHeight)
        return false;

    col = (p.x - rowLabelWidth) / cell;
    row = (p.y - headerHeight) / cell;

    return juce::isPositiveAndBelow (row, (int) rows.size()) && juce::isPositiveAndBelow (col, numCols);
}

void RoutingMatrixComponent::paint (juce::Graphics& g)
{
    g.fillAll (hl::colours::background);

    const auto clip = g.getClipBounds();
    const int rowCount = (int) rows.size();

    const int r0 = juce::jmax (0, (clip.getY() - headerHeight) / cell);
    const int r1 = juce::jmin (rowCount - 1, (clip.getBottom() - headerHeight) / cell);
    const int c0 = juce::jmax (0, (clip.getX() - rowLabelWidth) / cell);
    const int c1 = juce::jmin (numCols - 1, (clip.getRight() - rowLabelWidth) / cell);

    // --- Celdas ---
    for (int r = r0; r <= r1; ++r)
    {
        for (int c = c0; c <= c1; ++c)
        {
            const auto rect = juce::Rectangle<int> (rowLabelWidth + c * cell, headerHeight + r * cell, cell, cell);

            g.setColour (((c / 8) % 2 == 0) ? hl::colours::strip : hl::colours::stripAlt);
            g.fillRect (rect);

            if (r == hoverRow || c == hoverCol)
            {
                g.setColour (juce::Colours::white.withAlpha (0.07f));
                g.fillRect (rect);
            }

            g.setColour (hl::colours::outline.withAlpha (0.55f));
            g.drawRect (rect, 1);

            if (isOn (r, c))
            {
                g.setColour (hl::colours::accent);
                g.fillRoundedRectangle (rect.toFloat().reduced (4.0f), 3.0f);
            }
        }
    }

    // --- Cabeceras fijas (siguen al desplazamiento) ---
    const auto view = viewport.getViewArea();

    // Columnas
    const auto headerRect = juce::Rectangle<int> (view.getX(), view.getY(), view.getWidth(), headerHeight);
    g.setColour (hl::colours::header);
    g.fillRect (headerRect);

    g.setFont (11.0f);

    for (int c = juce::jmax (0, (view.getX() - rowLabelWidth) / cell);
         c < numCols && rowLabelWidth + c * cell < view.getRight(); ++c)
    {
        const auto rect = juce::Rectangle<int> (rowLabelWidth + c * cell, view.getY(), cell, headerHeight);
        g.setColour (c == hoverCol ? juce::Colours::white : hl::colours::text);
        g.drawText (juce::String (c + 1), rect, juce::Justification::centred);

        g.setColour (hl::colours::outline);
        g.drawVerticalLine (rect.getX(), (float) rect.getY(), (float) rect.getBottom());
    }

    // Filas
    const auto labelRect = juce::Rectangle<int> (view.getX(), view.getY(), rowLabelWidth, view.getHeight());
    g.setColour (hl::colours::header);
    g.fillRect (labelRect);

    for (int r = juce::jmax (0, (view.getY() - headerHeight) / cell);
         r < rowCount && headerHeight + r * cell < view.getBottom(); ++r)
    {
        const auto rect = juce::Rectangle<int> (view.getX(), headerHeight + r * cell, rowLabelWidth, cell);

        if (r % 2 == 1)
        {
            g.setColour (juce::Colours::white.withAlpha (0.03f));
            g.fillRect (rect);
        }

        g.setColour (r == hoverRow ? juce::Colours::white : hl::colours::text);
        g.setFont (12.0f);
        g.drawText (rowLabel (r), rect.reduced (6, 0), juce::Justification::centredLeft, true);

        g.setColour (hl::colours::outline);
        g.drawHorizontalLine (rect.getBottom() - 1, (float) rect.getX(), (float) rect.getRight());
    }

    // Esquina
    const auto corner = juce::Rectangle<int> (view.getX(), view.getY(), rowLabelWidth, headerHeight);
    g.setColour (hl::colours::header.brighter (0.08f));
    g.fillRect (corner);
    g.setColour (hl::colours::textDim);
    g.setFont (11.0f);
    g.drawText (mode == Mode::inputs ? hl::T ("Canal  ←  entrada") : hl::T ("Canal  →  salida"),
                corner.reduced (6, 0), juce::Justification::centredLeft);
}

void RoutingMatrixComponent::mouseMove (const juce::MouseEvent& e)
{
    int r = -1, c = -1;

    if (! cellAt (e.getPosition(), r, c))
        r = c = -1;

    if (r != hoverRow || c != hoverCol)
    {
        hoverRow = r;
        hoverCol = c;
        repaint (viewport.getViewArea());
    }
}

void RoutingMatrixComponent::mouseExit (const juce::MouseEvent&)
{
    hoverRow = hoverCol = -1;
    repaint (viewport.getViewArea());
}

void RoutingMatrixComponent::mouseDown (const juce::MouseEvent& e)
{
    int r = 0, c = 0;

    if (! cellAt (e.getPosition(), r, c))
        return;

    const auto& row = rows[(size_t) r];

    if (mode == Mode::inputs)
    {
        const bool already = engine.getStrip (row.strip).inputSource[row.channel].load() == c;
        engine.setInputSource (row.strip, row.channel, already ? -1 : c);
    }
    else
    {
        engine.setOutputRouted (row.strip, row.channel, c, ! engine.isOutputRouted (row.strip, row.channel, c));
    }

    seenRouting = engine.getRoutingVersion();
    repaint (viewport.getViewArea());
}

//==============================================================================
RoutingPanel::RoutingPanel (AudioEngine& engine)
{
    auto* inputs  = new RoutingMatrixComponent (engine, RoutingMatrixComponent::Mode::inputs,  inputsViewport);
    auto* outputs = new RoutingMatrixComponent (engine, RoutingMatrixComponent::Mode::outputs, outputsViewport);

    inputsViewport.setViewedComponent (inputs, true);
    outputsViewport.setViewedComponent (outputs, true);
    inputsViewport.setScrollBarsShown (true, true);
    outputsViewport.setScrollBarsShown (true, true);
    inputsViewport.onScroll  = [inputs]  { inputs->repaint(); };
    outputsViewport.onScroll = [outputs] { outputs->repaint(); };

    tabs.setTabBarDepth (30);
    tabs.setOutline (0);
    tabs.addTab (hl::T ("Entradas  (interfaz → canales)"), hl::colours::panel, &inputsViewport, false);
    tabs.addTab (hl::T ("Salidas  (canales → interfaz)"),  hl::colours::panel, &outputsViewport, false);
    addAndMakeVisible (tabs);
}

RoutingPanel::~RoutingPanel() = default;

void RoutingPanel::resized()
{
    tabs.setBounds (getLocalBounds());
}

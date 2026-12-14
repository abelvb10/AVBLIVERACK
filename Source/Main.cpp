#include <juce_audio_utils/juce_audio_utils.h>
#include "MainComponent.h"
#include "PluginLibrary.h"

class AVBLiveRackApplication : public juce::JUCEApplication
{
public:
    AVBLiveRackApplication() = default;

    const juce::String getApplicationName() override       { return "AVBLiveRack"; }
    const juce::String getApplicationVersion() override    { return "0.2.0"; }
    // El escaner de plugins relanza el programa varias veces a la vez: esas copias si se permiten.
    bool moreThanOneInstanceAllowed() override
    {
        return PluginLibrary::isScanWorkerCommand (getCommandLineParameters());
    }

    void initialise (const juce::String& commandLine) override
    {
        // Modo escaner: carga UN plugin, escribe lo que contiene y termina (sin ventana).
        if (PluginLibrary::isScanWorkerCommand (commandLine))
        {
            setApplicationReturnValue (PluginLibrary::runScanWorker (commandLine));
            quit();
            return;
        }

        // Tema oscuro para toda la aplicacion (menus, desplegables, selector de audio...)
        lookAndFeel.setColourScheme (juce::LookAndFeel_V4::getMidnightColourScheme());
        lookAndFeel.setColour (juce::PopupMenu::backgroundColourId, hl::colours::panel);
        lookAndFeel.setColour (juce::PopupMenu::highlightedBackgroundColourId, hl::colours::accent);
        lookAndFeel.setColour (juce::ResizableWindow::backgroundColourId, hl::colours::background);
        juce::LookAndFeel::setDefaultLookAndFeel (&lookAndFeel);

        mainWindow = std::make_unique<MainWindow> (getApplicationName());
    }

    void shutdown() override
    {
        mainWindow = nullptr;
        juce::LookAndFeel::setDefaultLookAndFeel (nullptr);
    }

    void systemRequestedQuit() override
    {
        quit();
    }

    void anotherInstanceStarted (const juce::String&) override {}

    class MainWindow : public juce::DocumentWindow
    {
    public:
        explicit MainWindow (juce::String name)
            : juce::DocumentWindow (name, hl::colours::background, juce::DocumentWindow::allButtons)
        {
            setUsingNativeTitleBar (true);
            setContentOwned (new MainComponent(), true);
            setResizable (true, true);
            setResizeLimits (1100, 640, 4000, 3000);
            centreWithSize (getWidth(), getHeight());
            setVisible (true);
        }

        void closeButtonPressed() override
        {
            juce::JUCEApplication::getInstance()->systemRequestedQuit();
        }

    private:
        JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (MainWindow)
    };

private:
    juce::LookAndFeel_V4 lookAndFeel;
    std::unique_ptr<MainWindow> mainWindow;
};

START_JUCE_APPLICATION (AVBLiveRackApplication)

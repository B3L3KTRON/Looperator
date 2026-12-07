#include "Engine/Engine.h"
#include "UI/MainComponent.h"
#include "UI/LookAndFeel.h"
#include <juce_gui_extra/juce_gui_extra.h>

namespace lr
{
class MainWindow : public juce::DocumentWindow
{
public:
    MainWindow (Engine& e)
        : juce::DocumentWindow ("Looperat", Colours::bg, juce::DocumentWindow::allButtons)
    {
        setUsingNativeTitleBar (true);
        setContentOwned (new ScalingRoot (e), false);
        setResizable (true, true);
        setResizeLimits (960, 564, 4000, 2400);
        auto area = juce::Desktop::getInstance().getDisplays().getPrimaryDisplay()->userArea;
        const float s = juce::jmin (1.0f, area.getWidth() * 0.96f / MainComponent::designW,
                                    area.getHeight() * 0.94f / MainComponent::designH);
        centreWithSize ((int) (MainComponent::designW * s), (int) (MainComponent::designH * s));
        setVisible (true);
        if (auto* root = dynamic_cast<ScalingRoot*> (getContentComponent()))
            root->main.grabKeyboardFocus();
    }

    void closeButtonPressed() override { juce::JUCEApplication::getInstance()->systemRequestedQuit(); }
};

/** Drives the engine without an audio device (LOOPERAT_FAKE_AUDIO=1) – for UI tests / screenshots. */
class FakeAudio : private juce::HighResolutionTimer
{
public:
    explicit FakeAudio (Engine& e) : engine (e)
    {
        engine.prepare (48000.0, 512);
        startTimer (10);
    }
    ~FakeAudio() override { stopTimer(); }
private:
    void hiResTimerCallback() override
    {
        float l[480] = {}, r[480] = {}, il[480] = {}, ir[480] = {};
        float* out[2] = { l, r };
        const float* in[2] = { il, ir };
        engine.processBlock (in, 2, out, 2, 480); // 10 ms @ 48 kHz
    }
    Engine& engine;
};

class LooperatApplication : public juce::JUCEApplication
{
public:
    const juce::String getApplicationName() override { return "Looperat"; }
    const juce::String getApplicationVersion() override { return JUCE_APPLICATION_VERSION_STRING; }
    bool moreThanOneInstanceAllowed() override { return false; }

    void initialise (const juce::String&) override
    {
        juce::LookAndFeel::setDefaultLookAndFeel (&lnf);
        engine = std::make_unique<Engine>();
        engine->initialiseDevices();
        window = std::make_unique<MainWindow> (*engine);
        if (juce::SystemStats::getEnvironmentVariable ("LOOPERAT_FAKE_AUDIO", {}) == "1"
            && engine->deviceManager.getCurrentAudioDevice() == nullptr)
            fakeAudio = std::make_unique<FakeAudio> (*engine);

        // crash safety: the flag file survives only if the last session did not quit normally
        if (engine->markRunning() && Engine::autosaveFile().existsAsFile())
        {
            const auto age = juce::Time::getCurrentTime() - Engine::autosaveFile().getLastModificationTime();
            juce::AlertWindow::showOkCancelBox (juce::MessageBoxIconType::WarningIcon,
                U8 ("Looperat wurde nicht normal beendet"),
                U8 ("Soll der letzte automatisch gesicherte Stand wiederhergestellt werden?\n(gesichert vor ")
                    + age.getDescription() + U8 (" – Loops, Effekte, Pattern, Auswahl)"),
                U8 ("Wiederherstellen"), U8 ("Leer starten"), nullptr,
                juce::ModalCallbackFunction::create ([this] (int r) { if (r == 1 && engine != nullptr) engine->restoreAutosave(); }));
        }
    }

    void shutdown() override
    {
        if (engine != nullptr)
        {
            engine->saveSettings();
            engine->stopOutputRecording();
            engine->autosave();
            engine->markCleanExit();
        }
        fakeAudio.reset();
        window.reset();
        engine.reset();
        juce::LookAndFeel::setDefaultLookAndFeel (nullptr);
    }

    void systemRequestedQuit() override
    {
        if (engine != nullptr && engine->params["lock"].on())
        {
            // LOCK: never quit by accident on stage
            juce::AlertWindow::showOkCancelBox (juce::MessageBoxIconType::QuestionIcon, U8 ("Looperat beenden?"),
                                                U8 ("LOCK ist aktiv (Live-Modus). Wirklich beenden?"), U8 ("Beenden"), "Weiterspielen", nullptr,
                                                juce::ModalCallbackFunction::create ([this] (int r) { if (r == 1) quit(); }));
            return;
        }
        quit();
    }

private:
    LooperatLookAndFeel lnf;
    std::unique_ptr<Engine> engine;
    std::unique_ptr<MainWindow> window;
    std::unique_ptr<FakeAudio> fakeAudio;
};

} // namespace lr

START_JUCE_APPLICATION (lr::LooperatApplication)

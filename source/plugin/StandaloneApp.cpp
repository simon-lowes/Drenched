#include "AppDesk.h"
#include "AppWindow.h"

#if JUCE_MAC
 #include "MicrophonePermission.h"
#endif

#include <juce_audio_utils/juce_audio_utils.h>
#include <juce_gui_extra/juce_gui_extra.h>

#include <juce_audio_plugin_client/Standalone/juce_StandaloneFilterWindow.h>

namespace drenched
{

/** The standalone app: the plugin, playing through the computer's own audio devices, in a window
    of its own. It takes the place of JUCE's (StandaloneFilterApp, in
    juce_audio_plugin_client_Standalone.cpp), reads the same settings file, and has JUCE's
    StandalonePluginHolder play the plugin. What JUCE's window offers in a menu and in grey
    windows, the plugin's own interface shows here (AppControls). */
class StandaloneApp final : public juce::JUCEApplication,
                            private juce::Timer
{
public:
    StandaloneApp()
    {
        juce::PropertiesFile::Options options;
        options.applicationName = JucePlugin_Name;
        options.filenameSuffix = ".settings";
        options.osxLibrarySubFolder = "Application Support";
       #if JUCE_LINUX || JUCE_BSD
        options.folderName = "~/.config";
       #endif

        properties.setStorageParameters (options);
    }

    const juce::String getApplicationName() override { return JucePlugin_Name; }
    const juce::String getApplicationVersion() override { return JucePlugin_VersionString; }
    bool moreThanOneInstanceAllowed() override { return true; }

    void initialise (const juce::String&) override
    {
        auto& settings = *properties.getUserSettings();
        AppAudio::takeOver (settings);

        // Asked for no channels, it opens no device: AppAudio does, once the window is there.
        using Channels = juce::StandalonePluginHolder::PluginInOuts;
        plugin = std::make_unique<juce::StandalonePluginHolder> (&settings, false, juce::String(), nullptr,
                                                                 juce::Array<Channels> { Channels { 0, 0 } });

        const auto changed = [this]
        {
            if (desk != nullptr && desk->onChange != nullptr)
                desk->onChange();
        };

        audio = std::make_unique<AppAudio> (plugin->deviceManager, settings, plugin->getMuteInputValue(), outside (changed));
        session = std::make_unique<AppSession> (*plugin->processor, settings,
                                                [] { return juce::createPluginFilterOfType (juce::AudioProcessor::wrapperType_Standalone); },
                                                changed);
        desk = std::make_unique<AppDesk> (*audio, *session, [this] (juce::Colour ground)
        {
            if (window != nullptr)
                window->wear (ground);
        });
        desk->giveTo (*plugin->processor);

        if (! juce::Desktop::getInstance().getDisplays().displays.isEmpty())
            window = std::make_unique<AppWindow> (*plugin->processor, settings, [this] { systemRequestedQuit(); });

        audio->follow();
        startTimer (20 * 1000);
    }

    void shutdown() override
    {
        stopTimer();
        window = nullptr;
        desk = nullptr;
        session = nullptr;
        audio = nullptr;
        plugin = nullptr;
        properties.saveIfNeeded();
    }

    void systemRequestedQuit() override
    {
        if (plugin != nullptr)
            plugin->savePluginState();

        if (! juce::ModalComponentManager::getInstance()->cancelAllModalComponents())
            return quit();

        // Once the windows that were open have gone.
        juce::Timer::callAfterDelay (100, []
        {
            if (auto* app = juce::JUCEApplicationBase::getInstance())
                app->systemRequestedQuit();
        });
    }

private:
    /** Keeps the session now and then, so that a crash or a power cut doesn't take it all. */
    void timerCallback() override { plugin->savePluginState(); }

    static AppAudio::Outside outside (std::function<void()> changed)
    {
       #if JUCE_MAC
        return { microphonePermission, askForMicrophone, std::move (changed) };
       #else
        return { [] { return AppAudio::Permission::given; }, nullptr, std::move (changed) };
       #endif
    }

    juce::ApplicationProperties properties;
    std::unique_ptr<juce::StandalonePluginHolder> plugin;
    std::unique_ptr<AppAudio> audio;
    std::unique_ptr<AppSession> session;
    std::unique_ptr<AppDesk> desk;
    std::unique_ptr<AppWindow> window;
};

} // namespace drenched

JUCE_CREATE_APPLICATION_DEFINE (drenched::StandaloneApp)

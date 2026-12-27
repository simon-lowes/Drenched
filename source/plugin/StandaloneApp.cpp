#include "AppInput.h"

#if JUCE_MAC
 #include "MicrophonePermission.h"
#endif

#include <juce_audio_utils/juce_audio_utils.h>
#include <juce_gui_extra/juce_gui_extra.h>

#include <juce_audio_plugin_client/Standalone/juce_StandaloneFilterWindow.h>

namespace drenched
{

/** The standalone app. It does what JUCE's own does (StandaloneFilterApp, in
    juce_audio_plugin_client_Standalone.cpp, which offers nothing to change it by), with the
    same settings file, except that it opens the audio input only while it is heard: see
    AppInput. */
class StandaloneApp final : public juce::JUCEApplication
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
        AppInput::setAside (settings);

        auto holder = std::make_unique<juce::StandalonePluginHolder> (&settings, false, juce::String(), nullptr,
                                                                      juce::Array<Channels> { Channels { 0, 2 } });

        // The inputs were left out only of what opens at the start. The settings window offers
        // them, and the window says that they are muted.
        holder->channelConfiguration.clear();
        holder->processorHasPotentialFeedbackLoop = true;
        plugin = holder.get();

        if (juce::Desktop::getInstance().getDisplays().displays.isEmpty())
        {
            withoutWindow = std::move (holder);
        }
        else
        {
            window = std::make_unique<juce::StandaloneFilterWindow> (getApplicationName(),
                                                                     juce::LookAndFeel::getDefaultLookAndFeel()
                                                                         .findColour (juce::ResizableWindow::backgroundColourId),
                                                                     std::move (holder));
            window->setVisible (true);
        }

        input = std::make_unique<AppInput> (plugin->deviceManager, settings, plugin->getMuteInputValue(), outside());
        input->follow();
    }

    void shutdown() override
    {
        input = nullptr;
        plugin = nullptr;
        window = nullptr;
        withoutWindow = nullptr;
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
    using Channels = juce::StandalonePluginHolder::PluginInOuts;

    AppInput::Outside outside()
    {
        return
        {
           #if JUCE_MAC
            microphonePermission,
            askForMicrophone,
           #else
            [] { return AppInput::Permission::given; },
            nullptr,
           #endif
            [this] (const juce::String& heading, const juce::String& message)
            {
                juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::InfoIcon, heading, message, {}, window.get());
            }
        };
    }

    juce::ApplicationProperties properties;
    std::unique_ptr<juce::StandaloneFilterWindow> window;
    std::unique_ptr<juce::StandalonePluginHolder> withoutWindow;
    juce::StandalonePluginHolder* plugin = nullptr;
    std::unique_ptr<AppInput> input;
};

} // namespace drenched

JUCE_CREATE_APPLICATION_DEFINE (drenched::StandaloneApp)

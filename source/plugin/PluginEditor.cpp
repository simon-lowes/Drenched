#include "PluginEditor.h"
#include "ChannelLayouts.h"
#include "MovedFiles.h"
#include "Settings.h"
#include "WebView.h"

#include <DrenchedUI.h>

#include <algorithm>
#include <cmath>
#include <cstring>

namespace drenched
{

namespace
{
    juce::String mimeTypeFor (const juce::String& path)
    {
        const auto ext = path.fromLastOccurrenceOf (".", false, false).toLowerCase();

        if (ext == "html")  return "text/html; charset=utf-8";
        if (ext == "css")   return "text/css; charset=utf-8";
        if (ext == "js")    return "text/javascript; charset=utf-8";
        if (ext == "woff2") return "font/woff2";
        if (ext == "jpg")   return "image/jpeg";
        if (ext == "png")   return "image/png";
        if (ext == "webp")  return "image/webp";
        if (ext == "svg")   return "image/svg+xml";
        if (ext == "json")  return "application/json";

        return "application/octet-stream";
    }

    /** The output's usual name, for the page's Stage meters: 2.0, 5.1, 7.1.4 and so on. */
    juce::String outputLayoutName (const juce::AudioProcessor& processor)
    {
        return channelLayouts::nameOf (channelLayouts::speakersOf (processor.getChannelLayoutOfBus (false, 0)));
    }

    /** What the window shows where Windows has no WebView2 runtime: what's missing, and a
        way to get it. The plug-in plays as usual meanwhile. */
    class MissingWebView final : public juce::Component
    {
    public:
        MissingWebView()
        {
            message.setText ("Drenched's window needs Microsoft's WebView2 runtime, which isn't on this computer. "
                             "Install it, then close this window and open it again. Drenched plays as usual meanwhile.",
                             juce::dontSendNotification);
            message.setJustificationType (juce::Justification::centred);
            message.setFont (juce::FontOptions (17.0f));
            message.setColour (juce::Label::textColourId, juce::Colours::white);
            addAndMakeVisible (message);

            download.setButtonText ("Get WebView2 from Microsoft");
            download.onClick = [] { juce::URL (webView::downloadUrl).launchInDefaultBrowser(); };
            addAndMakeVisible (download);
        }

        void paint (juce::Graphics& g) override
        {
            g.fillAll (juce::Colours::black);
        }

        void resized() override
        {
            auto area = getLocalBounds().withSizeKeepingCentre (juce::jmin (520, getWidth() - 40), 150);
            message.setBounds (area.removeFromTop (100));
            download.setBounds (area.removeFromBottom (36).withSizeKeepingCentre (260, 36));
        }

    private:
        juce::Label message;
        juce::TextButton download;
    };
}

DrenchedEditor::DrenchedEditor (DrenchedProcessor& p)
    : AudioProcessorEditor (p),
      processor (p),
      state (p.getState()),
      messages (p, p.getLicence(), *reports, watch, *this, settings::importedFolder(), settings::crashFolder(), settings::presetsFolder()),
      web (makeOptions())
{
    state.state.addListener (this);
    processor.getLicence().addChangeListener (this);
    reports->addChangeListener (this);

    web.onFile = [safe = juce::Component::SafePointer<DrenchedEditor> (this)] (const juce::File& file)
    {
        juce::MessageManager::callAsync ([safe, file]
        {
            // As the page does with a file it takes: a session whose file is missing keeps its settings.
            // Never auto-trust or load network/device paths from WebView navigation; only FileChooser trusts shares.
            if (safe != nullptr && ! movedFiles::isNetworkPath (file.getFullPathName())
                && file.hasFileExtension ("wav;wave;amb;aif;aiff;flac;sofa"))
            {
                safe->processor.loadImpulseResponseAsync (file, static_cast<bool> (safe->processor.impulseResponseInfo()["missing"]));
            }
        });
    };

    // Without a web view the page never loads, so nothing is ever sent to it.
    if (webView::runtimeAvailable())
    {
        addAndMakeVisible (web);
        web.goToURL (juce::WebBrowserComponent::getResourceProviderRoot());
        messages.noticePicture(); // so that it is there when the page is
    }
    else
    {
        missingWebView = std::make_unique<MissingWebView>();
        addAndMakeVisible (*missingWebView);
    }

    const auto savedWidth = static_cast<int> (processor.getUiState().getProperty (UiIDs::width, 0));

    // The web view is a window of its own, over anything JUCE draws in this one: the corner to
    // drag is the page's (cornerDragged). Only the panel shown without a web view needs JUCE's.
    setResizable (true, missingWebView != nullptr);
    setResizeLimits (WindowSize::minWidth, size.heightFor (WindowSize::minWidth), WindowSize::maxWidth, size.heightFor (WindowSize::maxWidth));
    getConstrainer()->setFixedAspectRatio (static_cast<double> (WindowSize::designWidth) / size.designHeight);

    // It opens on the screen the pointer is on: the click that opens it was there.
    open (savedWidth > 0 ? savedWidth : WindowSize::designWidth, juce::Desktop::getMousePosition());

    if (auto* app = processor.app())
    {
        app->onChange = [this] { sendApp(); };

        // The app's keys work without a click into the page first. In a DAW they are the DAW's
        // until somebody clicks there.
        setWantsKeyboardFocus (true);
    }
}

DrenchedEditor::~DrenchedEditor()
{
    stopTimer();

    if (auto* app = processor.app())
        app->onChange = nullptr;

    displayWindow = nullptr;
    messages.noticeUse (juce::Time::getMillisecondCounterHiRes(), true);
    processor.setEqSolo (WetEqualiser::noSolo); // a solo is a thing of the window
    processor.setWetOnly (false);
    processor.setSpeakerSolo (0);
    processor.stopTestSound();
    cancelPendingUpdate();
    reports->removeChangeListener (this);
    processor.getLicence().removeChangeListener (this);
    state.state.removeListener (this);
}

void DrenchedEditor::open (int width, juce::Point<int> where)
{
    const auto* display = juce::Desktop::getInstance().getDisplays().getDisplayForPoint (where.toFloat());
    const auto taken = size.take (width, display != nullptr ? display->userBounds.toNearestInt() : juce::Rectangle<int>());

    setSize (taken, size.heightFor (taken));
}

//==============================================================================
juce::WebBrowserComponent::Options DrenchedEditor::pageOptions()
{
    using Options = juce::WebBrowserComponent::Options;

    auto options = Options()
        .withNativeIntegrationEnabled()
        .withKeepPageLoadedWhenBrowserIsHidden()
        .withResourceProvider ([this] (const auto& url) { return getResource (url); });

   #if JUCE_WINDOWS
    options = options.withBackend (Options::Backend::webview2)
                     .withWinWebView2Options (Options::WinWebView2()
                                                  .withUserDataFolder (settings::webViewDataFolder())
                                                  .withStatusBarDisabled()
                                                  .withBuiltInErrorPageDisabled()
                                                  .withBackgroundColour (juce::Colours::black));
   #endif

    return options;
}

juce::WebBrowserComponent::Options DrenchedEditor::makeOptions()
{
    auto options = pageOptions();

    // Every event the page sends goes to PageMessages, which does what it says.
    for (const auto& name : PageMessages::names())
        options = options.withEventListener (name, [this, name] (const juce::var& v) { messages.handle (name, v); });

    auto initial = std::make_unique<juce::DynamicObject>();
    initial->setProperty ("params", parameterValues (false));
    initial->setProperty ("ui", uiValues());
    initial->setProperty ("licence", processor.getLicence().status());
    initial->setProperty ("report", messages.reportInfo (false));
    initial->setProperty ("version", DrenchedProcessor::versionNumber());
    initial->setProperty ("build", DrenchedProcessor::buildNumber());
    initial->setProperty ("bits", static_cast<int> (sizeof (void*) * 8));
    initial->setProperty ("tipsSeen", settings::loadTipsSeen());
    initial->setProperty ("prefs", settings::loadPrefs());
    initial->setProperty ("library", library::forInterface());

    if (auto* app = processor.app())
        initial->setProperty ("app", app->state());

    return options.withInitialisationData ("drenched", juce::var (initial.release()));
}

std::optional<juce::WebBrowserComponent::Resource> DrenchedEditor::getResource (const juce::String& url) const
{
    const auto resourceOf = [] (const void* data, size_t bytes, const juce::String& type)
    {
        juce::WebBrowserComponent::Resource resource;
        resource.data.resize (bytes);
        std::memcpy (resource.data.data(), data, bytes);
        resource.mimeType = type;
        return resource;
    };

    // The picture of the person's own impulse response.
    auto path = url.upToFirstOccurrenceOf ("?", false, false);

    if (const auto* picture = messages.pictureAt (path); picture != nullptr && ! picture->isEmpty())
        return resourceOf (picture->getData(), picture->getSize(), "image/jpeg");

    // "/" is the page itself; everything else is addressed by file name, which is unique
    // across the interface tree (fonts, scripts, stylesheets and the space images).
    auto name = path == "/" ? juce::String ("index.html") : path.fromLastOccurrenceOf ("/", false, false);

    for (int i = 0; i < DrenchedUI::namedResourceListSize; ++i)
    {
        const auto* resourceName = DrenchedUI::namedResourceList[i];

        if (name != DrenchedUI::getNamedResourceOriginalFilename (resourceName))
            continue;

        int bytes = 0;
        const auto* data = DrenchedUI::getNamedResource (resourceName, bytes);

        if (data == nullptr || bytes <= 0)
            return std::nullopt;

        return resourceOf (data, static_cast<size_t> (bytes), mimeTypeFor (name));
    }

    return std::nullopt;
}

//==============================================================================
juce::var DrenchedEditor::parameterValues (bool onlyChanged)
{
    auto object = std::make_unique<juce::DynamicObject>();

    watch.takeChanges (onlyChanged, [this, &object] (const juce::String& id, float value)
    {
        // Automation that isn't a number plays the default (DrenchedProcessor::Setting), so show that.
        if (! std::isfinite (value))
            if (auto* parameter = state.getParameter (id))
                value = parameter->convertFrom0to1 (parameter->getDefaultValue());

        object->setProperty (id, static_cast<double> (value));
    });

    return juce::var (object.release());
}

juce::var DrenchedEditor::uiValues()
{
    auto ui = processor.getUiState();
    auto object = std::make_unique<juce::DynamicObject>();

    object->setProperty ("spaceId", processor.chosenSpaceId());
    object->setProperty ("locks", ui.getProperty (UiIDs::locks, "").toString());
    object->setProperty ("morphSpace", ui.getProperty (UiIDs::morphSpace, "").toString());
    object->setProperty ("mode", ui.getProperty (UiIDs::mode, "studio").toString());
    object->setProperty ("view", ui.getProperty (UiIDs::view, "plan").toString());
    object->setProperty ("graph", ui.getProperty (UiIDs::graph, "decay").toString());
    object->setProperty ("skin", ui.getProperty (UiIDs::skin, settings::loadDefaultSkin()).toString());
    object->setProperty ("speakers", ui.getProperty (UiIDs::speakers, "").toString());
    object->setProperty ("outputs", processor.outputSpeakerNames());
    sentLayout = outputLayoutName (processor);
    object->setProperty ("layout", sentLayout);
    sentGroupOuts = juce::JSON::toString (processor.groupOutputNames(), true);
    object->setProperty ("groupOuts", processor.groupOutputNames());
    sentSidechain = processor.sidechainState();
    object->setProperty ("sidechain", sentSidechain);
    object->setProperty ("spotMoves", DrenchedProcessor::movesAtSpot());
    object->setProperty ("ir", messages.withPicture (processor.impulseResponseInfo()));
    object->setProperty ("room", processor.describedRoomInfo());
    object->setProperty ("irRemark", processor.impulseResponseRemark());
    object->setProperty ("irError", ui.getProperty (UiIDs::irError, "").toString());
    object->setProperty ("irEvent", static_cast<int> (ui.getProperty (UiIDs::irEvent, 0)));
    object->setProperty ("scenes", processor.sceneList());
    object->setProperty ("newer", processor.savedByNewer());
    object->setProperty ("rig", rig::snapshot (ui));
    object->setProperty ("rigAck", processor.lastRigAck());
    sentShortened = processor.shortenedSeconds();
    object->setProperty ("shortened", sentShortened);
    sentTempo = std::round (processor.hostTempoBpm() * 100.0) / 100.0;
    object->setProperty ("bpm", sentTempo);

    if (const auto tempo = processor.ownTempo())
        object->setProperty ("tempo", *tempo);

    return juce::var (object.release());
}

juce::var DrenchedEditor::displayValues()
{
    auto ui = processor.getUiState();
    auto values = std::make_unique<juce::DynamicObject>();

    // What names the space, and the look. The rest it shows comes with the analysis.
    values->setProperty ("spaceId", processor.chosenSpaceId());
    values->setProperty ("skin", ui.getProperty (UiIDs::skin, settings::loadDefaultSkin()).toString());
    values->setProperty ("ir", processor.impulseResponseInfo());
    values->setProperty ("room", processor.describedRoomInfo());

    return juce::var (values.release());
}

void DrenchedEditor::sendFullState()
{
    uiDirty.store (false);

    auto object = std::make_unique<juce::DynamicObject>();
    object->setProperty ("params", parameterValues (false));
    object->setProperty ("ui", uiValues());
    web.emitEventIfBrowserIsVisible (PageEvents::state, juce::var (object.release()));

    lastCaptureStatus.clear();
    sendCaptureStatus();
    sendLicenceStatus();
    sentApp.clear();
    sendApp();
}

//==============================================================================
void DrenchedEditor::send (const juce::Identifier& event, const juce::var& payload)
{
    web.emitEventIfBrowserIsVisible (event, payload);

    if (event == PageEvents::library && displayWindow != nullptr)
    {
        displayWindow->send (event, payload);
        displayDirty.store (true); // a space it didn't know may be the one that plays
    }
}

void DrenchedEditor::pageReady()
{
    pageLoaded = true;
    sendFullState();
    startTimerHz (25);
    keyboardToPage(); // Windows has no web view to give it to any earlier
}

void DrenchedEditor::interfaceChanged()
{
    uiDirty.store (true);
    triggerAsyncUpdate();
}

void DrenchedEditor::captureChanged()
{
    sendCaptureStatus();
}

void DrenchedEditor::displaysOpened (bool open)
{
    displaysOpen = open;
    analysedAny = false; // opening them sends the analysis again
}

void DrenchedEditor::openDisplayWindow (const juce::String& view)
{
    if (displayWindow != nullptr)
    {
        displayWindow->toFront (true);
        return;
    }

    auto initial = std::make_unique<juce::DynamicObject>();
    initial->setProperty ("display", view.isEmpty() ? juce::String ("energy") : view);
    initial->setProperty ("ui", displayValues());
    initial->setProperty ("library", library::forInterface());

    // It only shows, so of all the page can send it is heard for these two.
    const auto options = pageOptions()
        .withEventListener ("ready", [this] (const juce::var&)
        {
            displayLoaded = displayDirty = true;
            analysedAny = false;
        })
        .withEventListener ("hostKey", [this] (const juce::var& key) { messages.handle ("hostKey", key); })
        .withInitialisationData ("drenched", juce::var (initial.release()));

    displayLoaded = false;
    displayWindow = std::make_unique<DisplayWindow> (options, getScreenBounds(), [this]
    {
        displayWindow = nullptr;
        displayLoaded = false;
    });
}

void DrenchedEditor::lookChosen (const juce::String& skin)
{
    settings::saveDefaultSkin (skin);
}

void DrenchedEditor::tipsSeen()
{
    settings::saveTipsSeen();
}

void DrenchedEditor::prefsChanged (const juce::var& prefs)
{
    settings::savePrefs (prefs);
}

juce::StringArray DrenchedEditor::recentSpaces()
{
    return settings::loadRecent();
}

void DrenchedEditor::spaceUsed (const juce::String& id)
{
    settings::saveRecent (id);
}

StartingPreset DrenchedEditor::startingPreset()
{
    return settings::loadStartingPreset();
}

void DrenchedEditor::startingPresetChosen (const StartingPreset& preset)
{
    settings::saveStartingPreset (preset);
}

void DrenchedEditor::showFolder (const juce::File& folder)
{
    folder.startAsProcess();
}

void DrenchedEditor::openInBrowser (const juce::URL& url)
{
    url.launchInDefaultBrowser();
}

void DrenchedEditor::copyToClipboard (const juce::String& text)
{
    juce::SystemClipboard::copyTextToClipboard (text);
}

juce::String DrenchedEditor::clipboardText()
{
    return juce::SystemClipboard::getTextFromClipboard();
}

void DrenchedEditor::cornerDragged (Corner what)
{
    if (what == Corner::usualSize)
    {
        processor.getUiState().setProperty (UiIDs::width, WindowSize::designWidth, nullptr);
        open (WindowSize::designWidth, getScreenBounds().getCentre());
        return;
    }

    // The mouse itself is asked, not the page: its distances are in the page's pixels, which
    // aren't the window's in a host that scales it, and they change as the page grows.
    const auto mouse = getMouseXYRelative();

    if (what == Corner::taken)
    {
        cornerTakenAt = mouse;
        sizeWhenTaken = getBounds();
    }
    else if (! sizeWhenTaken.isEmpty())
    {
        const auto moved = mouse - cornerTakenAt;
        getConstrainer()->setBoundsForComponent (this, getBounds().withSize (std::max (1, sizeWhenTaken.getWidth() + moved.x),
                                                                            std::max (1, sizeWhenTaken.getHeight() + moved.y)),
                                                 false, false, true, true);
    }
}

void DrenchedEditor::passKey (const HostKeys::Key& key)
{
    if (auto* peer = getPeer())
        hostKeys.pass (key, peer->getNativeHandle());
}

void DrenchedEditor::chooseImpulseResponse (bool keep)
{
    if (choosing)
        return; // already open

    // Finding a session's missing file keeps the session's settings; loading a new one
    // starts from the file's own decay.
    choosing = true;
    chooser = std::make_unique<juce::FileChooser> (keep ? "Find this session's impulse response" : "Load an impulse response, or all the files of a split one",
                                                   settings::loadIrFolder(), ownFiles::wildcard);

    chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles | juce::FileBrowserComponent::canSelectMultipleItems,
                          [this, keep] (const juce::FileChooser& fc)
                          {
                              // The chooser stays alive until the next one replaces it, since
                              // it may still be in use while this runs.
                              const auto files = fc.getResults();
                              choosing = false;

                              if (files.isEmpty())
                                  return; // cancelled

                              settings::saveIrFolder (files.getFirst().getParentDirectory());

                              for (const auto& file : files)
                                  settings::trustShareOf (file);

                              processor.loadChosenFilesAsync ({ files.begin(), files.end() }, keep);
                          });
}

juce::File DrenchedEditor::ownIrFolder()
{
    return settings::loadIrLibrary();
}

void DrenchedEditor::chooseOwnIrFolder()
{
    if (choosing)
        return;

    const auto last = settings::loadIrLibrary();
    choosing = true;
    chooser = std::make_unique<juce::FileChooser> ("Choose the folder your impulse responses are in",
                                                   last.isDirectory() ? last : settings::loadIrFolder());

    chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectDirectories,
                          [this] (const juce::FileChooser& fc)
                          {
                              const auto folder = fc.getResult();
                              choosing = false;

                              if (! folder.isDirectory())
                                  return; // cancelled

                              settings::saveIrLibrary (folder);
                              settings::trustShareOf (folder);
                              messages.ownIrFolderChosen();
                          });
}

void DrenchedEditor::chooseRecordingToMatch()
{
    if (choosing)
        return;

    juce::AudioFormatManager formats;
    formats.registerBasicFormats();

    choosing = true;
    chooser = std::make_unique<juce::FileChooser> ("Match a room: choose a recording made in it", settings::loadMatchFolder(),
                                                   formats.getWildcardForAllFormats());

    chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                          [this] (const juce::FileChooser& fc)
                          {
                              const auto file = fc.getResult();
                              choosing = false;

                              if (file == juce::File())
                                  return; // cancelled

                              settings::saveMatchFolder (file.getParentDirectory());

                              auto listening = std::make_unique<juce::DynamicObject>();
                              listening->setProperty ("listening", true);
                              listening->setProperty ("file", file.getFileName());
                              web.emitEventIfBrowserIsVisible (PageEvents::matched, juce::var (listening.release()));

                              processor.matchRoomAsync (file, [editor = juce::Component::SafePointer<DrenchedEditor> (this)] (const juce::var& result)
                              {
                                  if (editor != nullptr)
                                      editor->web.emitEventIfBrowserIsVisible (PageEvents::matched, result);
                              });
                          });
}

void DrenchedEditor::chooseRecordingToCapture (bool clap)
{
    if (choosing)
        return;

    juce::AudioFormatManager formats;
    formats.registerBasicFormats();

    choosing = true;
    chooser = std::make_unique<juce::FileChooser> ("Capture a space: choose the recording you made in it, or all its files", settings::loadMatchFolder(),
                                                   formats.getWildcardForAllFormats());

    chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles | juce::FileBrowserComponent::canSelectMultipleItems,
                          [this, clap] (const juce::FileChooser& fc)
                          {
                              const auto files = fc.getResults();
                              choosing = false;

                              if (files.isEmpty())
                                  return; // cancelled

                              settings::saveMatchFolder (files.getFirst().getParentDirectory());
                              processor.useRecordingAsync (recordedCapture::Recording ({ files.begin(), files.end() }), clap);
                              sendCaptureStatus();
                          });
}

void DrenchedEditor::choosePhoto()
{
    if (choosing)
        return;

    choosing = true;
    chooser = std::make_unique<juce::FileChooser> ("Photograph a room: choose a picture of it", settings::loadPhotoFolder(),
                                                   "*.jpg;*.jpeg;*.png;*.gif");

    chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                          [this] (const juce::FileChooser& fc)
                          {
                              const auto file = fc.getResult();
                              choosing = false;

                              if (file == juce::File())
                                  return; // cancelled

                              settings::savePhotoFolder (file.getParentDirectory());

                              auto looking = std::make_unique<juce::DynamicObject>();
                              looking->setProperty ("looking", true);
                              looking->setProperty ("name", file.getFileNameWithoutExtension());
                              web.emitEventIfBrowserIsVisible (PageEvents::described, juce::var (looking.release()));

                              processor.describePhotoAsync (file, [editor = juce::Component::SafePointer<DrenchedEditor> (this)] (const juce::var& result)
                              {
                                  if (editor != nullptr)
                                      editor->web.emitEventIfBrowserIsVisible (PageEvents::described, result);
                              });
                          });
}

void DrenchedEditor::chooseOwnPicture()
{
    if (choosing)
        return;

    choosing = true;
    chooser = std::make_unique<juce::FileChooser> ("Your own impulse response: choose a picture of the space", settings::loadPhotoFolder(),
                                                   "*.jpg;*.jpeg;*.png;*.gif");

    chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                          [this] (const juce::FileChooser& fc)
                          {
                              const auto file = fc.getResult();
                              choosing = false;

                              if (file == juce::File())
                                  return; // cancelled

                              settings::savePhotoFolder (file.getParentDirectory());
                              messages.ownPictureChosen (file);
                          });
}

//==============================================================================
void DrenchedEditor::valueTreePropertyChanged (juce::ValueTree& tree, const juce::Identifier& property)
{
    const auto isUi = tree.getType() == UiIDs::tree && property != UiIDs::width;

    if (isUi)
        displayDirty.store (true); // also for what the page itself has set

    if ((! isUi && tree.getType() != SceneIDs::scene) || messages.isSettingInterface())
        return;

    uiDirty.store (true);
    triggerAsyncUpdate();
}

void DrenchedEditor::valueTreeChildAdded (juce::ValueTree& parent, juce::ValueTree&)
{
    if (parent.getType() == SceneIDs::tree)
    {
        uiDirty.store (true);
        triggerAsyncUpdate();
    }
}

void DrenchedEditor::valueTreeChildRemoved (juce::ValueTree& parent, juce::ValueTree&, int)
{
    valueTreeChildAdded (parent, parent);
}

void DrenchedEditor::valueTreeRedirected (juce::ValueTree&)
{
    // A session or preset replaced the whole state: the page needs every value again.
    watch.resendAll();

    // The app stays as wide as it is, whatever the width of the one that saved the session.
    if (processor.app() != nullptr)
        keepWidth();

    displayDirty.store (true);
    uiDirty.store (true);
    triggerAsyncUpdate();
}

void DrenchedEditor::handleAsyncUpdate()
{
    if (! pageLoaded || ! web.isShowing())
        return; // the flags stay set, and visibilityChanged() delivers them later

    auto object = std::make_unique<juce::DynamicObject>();
    object->setProperty ("params", parameterValues (true));

    if (uiDirty.exchange (false))
    {
        messages.noticePicture();
        object->setProperty ("ui", uiValues());
        messages.noticeSpace();
    }

    web.emitEventIfBrowserIsVisible (PageEvents::state, juce::var (object.release()));
}

void DrenchedEditor::sendCaptureStatus()
{
    if (! pageLoaded || ! web.isShowing())
        return;

    // Only changes are sent, so an idle capture costs nothing.
    const auto status = processor.captureStatus();
    const auto text = juce::JSON::toString (status, true);

    if (text == lastCaptureStatus)
        return;

    lastCaptureStatus = text;
    web.emitEventIfBrowserIsVisible (PageEvents::capture, status);
}

void DrenchedEditor::sendLicenceStatus()
{
    if (pageLoaded)
        web.emitEventIfBrowserIsVisible (PageEvents::licence, processor.getLicence().status());
}

void DrenchedEditor::sendApp()
{
    auto* const app = processor.app();

    if (app == nullptr || ! pageLoaded || ! web.isShowing())
        return;

    // The app says every second that something may have changed.
    const auto controls = app->state();
    const auto text = juce::JSON::toString (controls, true);

    if (text == sentApp)
        return;

    sentApp = text;
    web.emitEventIfBrowserIsVisible (PageEvents::app, controls);
}

void DrenchedEditor::changeListenerCallback (juce::ChangeBroadcaster* source)
{
    if (source == &reports.get())
    {
        if (pageLoaded)
            web.emitEventIfBrowserIsVisible (PageEvents::report, messages.reportInfo (false));
        return;
    }

    sendLicenceStatus();
}

void DrenchedEditor::timerCallback()
{
    if (! pageLoaded || ! web.isShowing())
    {
        // Some hosts keep a closed window, where nothing could stop the sound check.
        processor.stopTestSound();

        // Nor is there anything to feed the display with, which would stand still.
        if (displayWindow != nullptr)
            displayWindow->setVisible (false);

        return;
    }

    if (displayWindow != nullptr && ! displayWindow->isVisible())
    {
        displayWindow->setVisible (true);
        displayDirty.store (true); // what it missed meanwhile
        analysedAny = false;
    }

    sendCaptureStatus();
    messages.refreshListening();
    sendDisplays();
    messages.refreshSpots();
    messages.refreshNewer();
    messages.noticeUse (juce::Time::getMillisecondCounterHiRes());

    // Host automation, presets and the processor's own changes (a scene, a file's decay).
    if (watch.anyChanged())
        handleAsyncUpdate();

    // The host's tempo, for a synced pre-delay's length; to a hundredth of a beat a minute,
    // so a tempo ramp sends a little, not every block's rounding.
    if (const auto bpm = std::round (processor.hostTempoBpm() * 100.0) / 100.0; bpm != sentTempo)
    {
        sentTempo = bpm;
        auto tempo = std::make_unique<juce::DynamicObject>();
        tempo->setProperty ("bpm", bpm);
        web.emitEventIfBrowserIsVisible (PageEvents::tempo, juce::var (tempo.release()));
    }

    // The host can change the output layout, or turn group outputs or the sidechain on and off, with the
    // window open; the page's meters and Mics window follow.
    if (processor.shortenedSeconds() != sentShortened || outputLayoutName (processor) != sentLayout
        || juce::JSON::toString (processor.groupOutputNames(), true) != sentGroupOuts
        || processor.sidechainState() != sentSidechain)
    {
        uiDirty.store (true);
        triggerAsyncUpdate();
    }

    const auto peaks = processor.takePeaks();
    const std::array<float, 4> fresh { peaks.inL, peaks.inR, peaks.outL, peaks.outR };
    const auto speakerPeaks = processor.takeSpeakerPeaks();
    constexpr float fallPerTick = 1.4f; // dB at 25 Hz, about 35 dB per second
    bool anyAboveFloor = false;

    for (size_t i = 0; i < meterDb.size(); ++i)
    {
        const auto db = juce::Decibels::gainToDecibels (fresh[i], -60.0f);
        meterDb[i] = std::max (db, meterDb[i] - fallPerTick);
        anyAboveFloor = anyAboveFloor || meterDb[i] > -60.0f;
    }

    for (size_t i = 0; i < speakerDb.size(); ++i)
        speakerDb[i] = std::max (juce::Decibels::gainToDecibels (speakerPeaks[i], -60.0f), speakerDb[i] - fallPerTick);

    // The app's own input has a meter by itself, as a test sound or a capture is no part of it.
    auto* const app = processor.app();
    const auto inputDb = juce::Decibels::gainToDecibels (app != nullptr ? app->inputLevel() : 0.0f, -60.0f);
    anyAboveFloor = anyAboveFloor || inputDb > -60.0f;

    // The CPU readout rides with the meters four times a second, so a silent session
    // still shows what it costs.
    const auto cpuDue = ++ticksSinceCpu >= 6;

    if (! anyAboveFloor && ! metersWereLive && ! cpuDue)
        return;

    metersWereLive = anyAboveFloor;
    auto object = std::make_unique<juce::DynamicObject>();

    if (cpuDue)
    {
        ticksSinceCpu = 0;
        const auto load = processor.load();
        auto cpu = std::make_unique<juce::DynamicObject>();
        cpu->setProperty ("mean", std::round (load.meanPercent * 10.0f) / 10.0f);
        cpu->setProperty ("worst", std::round (load.worstPercent * 10.0f) / 10.0f);
        cpu->setProperty ("overruns", static_cast<int> (std::min<std::uint32_t> (load.overruns, 1u << 30)));
        cpu->setProperty ("paused", load.paused);
        cpu->setProperty ("valid", load.valid);
        object->setProperty ("cpu", juce::var (cpu.release()));
    }

    object->setProperty ("inL", meterDb[0]);
    object->setProperty ("inR", meterDb[1]);
    object->setProperty ("outL", meterDb[2]);
    object->setProperty ("outR", meterDb[3]);

    if (app != nullptr)
        object->setProperty ("mic", inputDb);

    juce::Array<juce::var> speakers;

    for (int i = 0; i < std::min (processor.getMainBusNumOutputChannels(), static_cast<int> (maxChannels)); ++i)
        speakers.add (speakerDb[static_cast<size_t> (i)]);

    object->setProperty ("spk", speakers);
    web.emitEventIfBrowserIsVisible (PageEvents::meters, juce::var (object.release()));
}

void DrenchedEditor::sendDisplays()
{
    if (displayLoaded && displayDirty.exchange (false))
    {
        auto object = std::make_unique<juce::DynamicObject>();
        object->setProperty ("ui", displayValues());
        displayWindow->send (PageEvents::state, juce::var (object.release()));
    }

    if (! displaysOpen && ! displayLoaded)
        return;

    juce::Array<juce::var> levels;

    for (const auto level : processor.wetSpectrum())
        levels.add (std::round (static_cast<double> (level) * 10.0) / 10.0);

    auto spectrum = std::make_unique<juce::DynamicObject>();
    spectrum->setProperty ("levels", levels);
    sendToDisplays (PageEvents::spectrum, juce::var (spectrum.release()));

    const auto version = processor.responseVersion();

    if (analysing || (analysedAny && version == analysedVersion))
        return;

    analysing = true;
    analysedVersion = version;

    processor.analyseResponseAsync ([editor = juce::Component::SafePointer<DrenchedEditor> (this)] (const juce::var& result)
    {
        if (editor == nullptr)
            return;

        editor->analysing = false;
        editor->analysedAny = ! result.isVoid();

        if (editor->analysedAny)
            editor->sendToDisplays (PageEvents::analysis, result);
    });
}

void DrenchedEditor::sendToDisplays (const juce::Identifier& event, const juce::var& payload)
{
    if (displaysOpen)
        web.emitEventIfBrowserIsVisible (event, payload);

    if (displayLoaded)
        displayWindow->send (event, payload);
}

//==============================================================================
void DrenchedEditor::paint (juce::Graphics& g)
{
    g.fillAll (juce::Colours::black);
}

void DrenchedEditor::resized()
{
    web.setBounds (getLocalBounds());

    if (missingWebView != nullptr)
        missingWebView->setBounds (getLocalBounds());

    keepWidth();
}

void DrenchedEditor::keepWidth()
{
    if (size.isToBeKept (getWidth()))
        processor.getUiState().setProperty (UiIDs::width, getWidth(), nullptr);
}

void DrenchedEditor::visibilityChanged()
{
    if (isShowing())
        triggerAsyncUpdate();
}

void DrenchedEditor::focusGained (FocusChangeType)
{
    // Once the system has finished with the change of windows.
    juce::MessageManager::callAsync ([safe = juce::Component::SafePointer<DrenchedEditor> (this)]
    {
        if (safe != nullptr)
            safe->keyboardToPage();
    });
}

void DrenchedEditor::keyboardToPage()
{
    if (hasKeyboardFocus (true) && missingWebView == nullptr)
        web.takeKeyboard();
}

} // namespace drenched

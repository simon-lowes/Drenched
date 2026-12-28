#pragma once

#include "AppAudio.h"
#include "AppControls.h"
#include "AppSession.h"

namespace drenched
{

/** What the interface offers in the standalone app: its audio devices (AppAudio), its sessions
    (AppSession), and the colour of the window's title bar, which follows the look. */
class AppDesk final : public AppControls
{
public:
    /** wear is given the look's ground colour each time that changes. */
    AppDesk (AppAudio&, AppSession&, std::function<void (juce::Colour ground)> wear);

    /** AppAudio's state(), and the session's in "session". */
    juce::var state() override;

    /** The message's "do" says what:
        - input (on): switches the audio input on or off
        - audio (open): the page opens or closes its audio settings, which need all the choices
        - pick (what, choice): picks a device or a setting of one (AppAudio::pick)
        - seen: the message has been read
        - new, open, save, back: the sessions
        - wear (ground): the look's ground colour, as "#101418" */
    void handle (const juce::var& message) override;

    float inputLevel() const override { return audio.level(); }

private:
    AppAudio& audio;
    AppSession& session;
    std::function<void (juce::Colour)> wear;
    bool choosing = false; // the page shows the audio settings
};

} // namespace drenched

#include "LicenceManager.h"
#include "Settings.h"

#include <juce_core/juce_core.h>

#ifndef DRENCHED_LICENCE_SERVER
 #define DRENCHED_LICENCE_SERVER "http://127.0.0.1:8787"
#endif

#ifndef DRENCHED_BETA
 #define DRENCHED_BETA 0
#endif

namespace drenched
{

namespace
{
    juce::PropertiesFile::Options fileOptions()
    {
        auto o = settings::options();
        o.filenameSuffix = "licence";
        return o;
    }

    std::string deviceIdentifier()
    {
        auto id = juce::SystemStats::getUniqueDeviceID();

        // Rare, but it can be empty; the computer's name still keeps one machine to one code.
        if (id.isEmpty())
            id = juce::SystemStats::getComputerName() + "/" + juce::SystemStats::getLogonName();

        return id.toStdString();
    }

    juce::String messageFor (const juce::String& error, const juce::String& serverMessage)
    {
        if (error == "computer-limit")
            return "This licence is already active on " + juce::String (licence::computersPerLicence)
                 + " computers. Deactivate it on one of them first (Licence, Deactivate this computer).";
        if (error == "unknown-licence")
            return "That licence number isn't one we sold. Check it against your purchase email.";
        if (error == "revoked")
            return "This licence number has been withdrawn. Contact support if that's a mistake.";
        if (error == "too-many-moves")
            return "This licence has moved between computers too often this year. Contact support and we'll sort it out.";
        if (error == "wrong-code")
            return "The activation server didn't accept this computer's activation code. Contact support and we'll free its place.";

        return serverMessage.isNotEmpty() ? serverMessage : "The activation server couldn't help with that. Try again in a minute.";
    }

    const juce::String unreachable = "Drenched couldn't reach the activation server. Check the internet connection, "
                                     "or activate without internet below.";
}

//==============================================================================
LicenceManager::Environment LicenceManager::Environment::system()
{
    Environment e;
    e.today = [] { return juce::Time::currentTimeMillis() / (24LL * 60 * 60 * 1000); };
    e.file = fileOptions().getDefaultFile();
    e.post = &LicenceManager::post;
    return e;
}

LicenceManager::LicenceManager (Environment e)
    : environment (std::move (e)),
      machineCode (licence::machineCode (deviceIdentifier()))
{
    // A beta never touches the licence file, so a tester's trial starts with the first release.
    if (isBeta())
        return;

    refresh();
    startTimer (60 * 1000); // the trial can end while a session is open
}

LicenceManager::~LicenceManager()
{
    stopTimer();
    network.removeAllJobs (true, 20000);
}

bool LicenceManager::isBeta() noexcept
{
    return DRENCHED_BETA != 0;
}

juce::String LicenceManager::server()
{
    return DRENCHED_LICENCE_SERVER;
}

std::optional<licence::Activation> LicenceManager::readCode (const juce::String& code) const
{
    auto a = licence::verifyActivationCode (code.toStdString(), licence::serverKey());

    if (a.has_value() && a->machine != machineCode)
        return std::nullopt;

    return a;
}

void LicenceManager::refresh()
{
    if (isBeta())
        return;

    juce::PropertiesFile file (environment.file, fileOptions());

    // A file that is there but can't be read (held open by another program, damaged, or
    // unreadable after a restore) says nothing about the licence. What was read last
    // stands, and nothing is written over it: that would lose the activation code in it.
    if (! file.isValidFile())
        return;

    const auto today = environment.today();
    activation = readCode (file.getValue ("code"));
    trialFirstDay = file.getValue ("trialStart").getLargeIntValue();
    auto changed = false;

    // A start put back (below) because the clock was behind, which the clock has now caught
    // up with: the clock was wrong, not the file, so the trial carries on from that start.
    // A start can't be later than today on a right clock, so this gives back no more days
    // than the trial had.
    if (file.containsKey ("trialStartBefore"))
    {
        const auto before = file.getValue ("trialStartBefore").getLargeIntValue();

        if (before <= today)
        {
            if (before > trialFirstDay)
            {
                trialFirstDay = before;
                file.setValue ("trialStart", juce::String (trialFirstDay));
            }

            file.removeValue ("trialStartBefore");
            changed = true;
        }
    }

    // A start further ahead than a whole trial is an edited file (a far-future start never
    // counts down) or a clock far behind, so the trial starts over from today: no more
    // than deleting the value gives. The start it had is kept, so a clock that was behind
    // gets its trial back as it was once it is right again. A clock set back by less keeps
    // its days.
    if (trialFirstDay <= 0 || trialFirstDay > today + licence::trialDays)
    {
        if (trialFirstDay > 0)
            file.setValue ("trialStartBefore",
                           juce::String (std::max<std::int64_t> (trialFirstDay, file.getValue ("trialStartBefore").getLargeIntValue())));

        trialFirstDay = today;
        file.setValue ("trialStart", juce::String (trialFirstDay));
        changed = true;
    }

    if (changed)
        file.saveIfNeeded();

    update();
}

void LicenceManager::open()
{
    if (busy)
        return;

    message.clear();
    messageIsError = false;
    refresh();
}

void LicenceManager::update()
{
    audioAllowed.store (activation.has_value() || licence::trialDaysLeft (trialFirstDay, environment.today()) > 0);
    sendChangeMessage();
}

void LicenceManager::timerCallback()
{
    if (! busy)
        refresh();
}

void LicenceManager::save (const juce::String& code)
{
    juce::PropertiesFile file (environment.file, fileOptions());

    if (code.isEmpty())
        file.removeValue ("code");
    else
        file.setValue ("code", code);

    file.saveIfNeeded();
}

void LicenceManager::finish (const juce::String& text, bool isError)
{
    busy = false;
    message = text;
    messageIsError = isError;
    update();
}

LicenceManager::Reply LicenceManager::post (const juce::String& path, const juce::var& body)
{
    constexpr juce::int64 maxReplyBytes = 64 * 1024;
    Reply reply;
    const auto url = juce::URL (server() + path).withPOSTData (juce::JSON::toString (body, true));
    const auto options = juce::URL::InputStreamOptions (juce::URL::ParameterHandling::inPostData)
                             .withExtraHeaders ("Content-Type: application/json")
                             .withConnectionTimeoutMs (15000)
                             .withStatusCode (&reply.status);

    if (auto stream = url.createInputStream (options))
    {
        juce::MemoryOutputStream response;

        if (response.writeFromInputStream (*stream, maxReplyBytes + 1) <= maxReplyBytes)
            reply.body = juce::JSON::parse (response.toString());
        else
            reply.status = 0;
    }
    else
    {
        reply.status = 0;
    }

    return reply;
}

void LicenceManager::activate (const juce::String& typedLicence)
{
    if (busy || isBeta())
        return;

    const auto key = licence::parseKey (typedLicence.toStdString());

    if (! key.has_value())
    {
        finish (typedLicence.trim().isEmpty() ? "Type your licence number first."
                                              : "That isn't a Drenched licence number. It has 25 letters and digits, "
                                                "like 7Q2KD-M9XRT-0BW4H-NC8VZ-3JPA6. Check for a mistyped character.", true);
        return;
    }

    busy = true;
    message = "Activating…";
    messageIsError = false;
    sendChangeMessage();

    auto* object = new juce::DynamicObject();
    object->setProperty ("licence", juce::String (*key));
    object->setProperty ("machine", juce::String (machineCode));
    const juce::var body (object);

    network.addJob ([weak = juce::WeakReference<LicenceManager> (this), post = environment.post, body]
    {
        const auto reply = post ("/v1/activate", body);

        juce::MessageManager::callAsync ([weak, reply]
        {
            auto* self = weak.get();

            if (self == nullptr)
                return;

            if (reply.status == 0)
                return self->finish (unreachable, true);

            if (reply.status != 200)
                return self->finish (messageFor (reply.body["error"].toString(), reply.body["message"].toString()), true);

            const auto code = reply.body["code"].toString();
            self->activation = self->readCode (code);

            if (! self->activation.has_value())
                return self->finish ("The activation server sent a code this copy of Drenched can't read. Update Drenched, then try again.", true);

            self->save (code);
            self->finish ("Activated. Thank you for buying Drenched.", false);
        });
    });
}

void LicenceManager::useCode (const juce::String& code)
{
    if (busy || isBeta())
        return;

    const auto a = licence::verifyActivationCode (code.toStdString(), licence::serverKey());

    if (! a.has_value())
        return finish ("That isn't a whole activation code. Copy all of it from the web page, from DRN1 to the end.", true);

    if (a->machine != machineCode)
        return finish ("That code is for another computer (" + juce::String (a->machine)
                       + "). Make one with this computer's code, " + juce::String (machineCode) + ".", true);

    activation = a;
    save (code.removeCharacters (" \t\r\n"));
    finish ("Activated. Thank you for buying Drenched.", false);
}

void LicenceManager::deactivate()
{
    if (busy || ! activation.has_value())
        return;

    busy = true;
    message = "Deactivating…";
    messageIsError = false;
    sendChangeMessage();

    // The server frees the place only for the computer holding the code it signed.
    juce::PropertiesFile file (environment.file, fileOptions());

    auto* object = new juce::DynamicObject();
    object->setProperty ("licence", juce::String (activation->key));
    object->setProperty ("machine", juce::String (machineCode));
    object->setProperty ("code", file.getValue ("code"));
    const juce::var body (object);

    network.addJob ([weak = juce::WeakReference<LicenceManager> (this), post = environment.post, body]
    {
        const auto reply = post ("/v1/deactivate", body);

        juce::MessageManager::callAsync ([weak, reply]
        {
            auto* self = weak.get();

            if (self == nullptr)
                return;

            if (reply.status == 0)
                return self->finish ("Deactivating needs the internet, so the activation server can free this computer's place. "
                                     "Connect and try again.", true);

            if (reply.status != 200)
                return self->finish (messageFor (reply.body["error"].toString(), reply.body["message"].toString()), true);

            self->activation.reset();
            self->save ({});
            self->finish ("This computer is deactivated. Its place is free for another computer.", false);
        });
    });
}

juce::var LicenceManager::status() const
{
    const auto daysLeft = licence::trialDaysLeft (trialFirstDay, environment.today());
    auto* object = new juce::DynamicObject();

    object->setProperty ("state", isBeta() ? "beta" : activation.has_value() ? "licensed" : daysLeft > 0 ? "trial" : "ended");
    object->setProperty ("name", activation.has_value() ? juce::String::fromUTF8 (activation->name.c_str()) : juce::String());
    object->setProperty ("licence", activation.has_value() ? juce::String (activation->key) : juce::String());
    object->setProperty ("daysLeft", daysLeft);
    object->setProperty ("machine", juce::String (machineCode));
    object->setProperty ("page", server() + "/activate");
    object->setProperty ("busy", busy);
    object->setProperty ("message", message);
    object->setProperty ("error", messageIsError);
    object->setProperty ("testKey", licence::usingTestKey());

    return juce::var (object);
}

} // namespace drenched

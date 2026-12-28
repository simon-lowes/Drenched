#include "AppDesk.h"

#include <optional>
#include <utility>

namespace drenched
{

namespace
{
    /** "#101418" as a colour, or none. */
    std::optional<juce::Colour> colourFrom (const juce::String& text)
    {
        const auto digits = text.substring (1);

        if (! text.startsWithChar ('#') || digits.length() != 6 || ! digits.containsOnly ("0123456789abcdefABCDEF"))
            return std::nullopt;

        return juce::Colour::fromString ("ff" + digits);
    }
}

AppDesk::AppDesk (AppAudio& a, AppSession& s, std::function<void (juce::Colour)> w)
    : audio (a), session (s), wear (std::move (w))
{
}

juce::var AppDesk::state()
{
    auto all = audio.state (choosing);
    all.getDynamicObject()->setProperty ("session", session.state());
    return all;
}

void AppDesk::handle (const juce::var& message)
{
    const auto what = message["do"].toString();
    const auto isTrue = [&message] (const char* key) { const auto value = message[key]; return value.isBool() && static_cast<bool> (value); };

    if (what == "input")
    {
        audio.switchInput (isTrue ("on"));
    }
    else if (what == "audio")
    {
        choosing = isTrue ("open");

        if (choosing)
            audio.look();
    }
    else if (what == "pick")
    {
        audio.pick (message["what"].toString(), message["choice"]);
    }
    else if (what == "seen")
    {
        audio.seen();
    }
    else if (what == "wear")
    {
        if (const auto ground = colourFrom (message["ground"].toString()))
            wear (*ground);
    }
    else if (what == "new")   session.startAnew();
    else if (what == "open")  session.chooseToOpen();
    else if (what == "save")  session.chooseToSave();
    else if (what == "back")  session.goBack();

    if (onChange != nullptr)
        onChange();
}

} // namespace drenched

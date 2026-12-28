#pragma once

#include "MovedFiles.h"
#include "WebView.h"

#include <juce_gui_extra/juce_gui_extra.h>

#include <functional>

namespace drenched
{

/** A web view of the interface. It shows only the interface's own page (webView::navigationFor):
    the page takes files dropped on it itself (PageMessages, dropIr), and one that gets past it
    is handed to onFile instead of opening in place of the interface. A web page opens in the
    person's browser, never in the window, where it would get the native bridge. */
struct InterfacePage final : juce::WebBrowserComponent
{
    using juce::WebBrowserComponent::WebBrowserComponent;

    bool pageAboutToLoad (const juce::String& url) override
    {
        switch (webView::navigationFor (url, getResourceProviderRoot()))
        {
            case webView::Navigation::load:
                return true;

            case webView::Navigation::openFile:
                if (onFile != nullptr && ! movedFiles::isNetworkPath (url))
                {
                    const auto file = juce::URL (url).getLocalFile();

                    if (! movedFiles::isNetworkPath (file.getFullPathName()))
                        onFile (file);
                }
                return false;

            case webView::Navigation::openInBrowser:
                juce::URL (url).launchInDefaultBrowser();
                return false;

            case webView::Navigation::refuse:
                break;
        }

        return false;
    }

    /** Gives the page the keyboard, as a click into it does. */
    void takeKeyboard();

    std::function<void (const juce::File&)> onFile;
};

} // namespace drenched

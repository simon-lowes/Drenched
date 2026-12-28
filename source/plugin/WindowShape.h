#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

namespace drenched
{

/** Keeps the shape and size of a window that has the system's own title bar. The system asks
    about the whole window, title bar and edges included, so what holds for the inside can't be
    given to the window as it is: the inside would come out too low by the title bar's height. */
class WindowShape final : public juce::BorderedComponentBoundsConstrainer,
                          private juce::ComponentListener
{
public:
    /** insideToKeep is what holds for the window's content. Both must outlive this. */
    WindowShape (juce::Component& windowToKeep, juce::ComponentBoundsConstrainer& insideToKeep);
    ~WindowShape() override;

    /** The width and height of the largest that the whole window can be in this part of a screen. */
    juce::Rectangle<int> largestIn (juce::Rectangle<int> screen) const;

    juce::ComponentBoundsConstrainer* getWrappedConstrainer() const override { return &inside; }
    juce::BorderSize<int> getAdditionalBorder() const override;

private:
    void componentMovedOrResized (juce::Component&, bool, bool) override { followScreen(); }
    void componentParentHierarchyChanged (juce::Component&) override { followScreen(); }
    void followScreen();

    juce::Component& window;
    juce::ComponentBoundsConstrainer& inside;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (WindowShape)
};

} // namespace drenched

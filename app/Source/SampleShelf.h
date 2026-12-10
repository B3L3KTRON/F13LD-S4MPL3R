#pragma once

#include "Sigil.h"
#include "Theme.h"

#include <f13ld/SampleData.h>

#include <juce_gui_basics/juce_gui_basics.h>

#include <functional>
#include <map>

/** The sample shelf ("parking lot"): every sample in the pool, ready to be
    dragged into the field. Files dropped on the shelf only load; they are
    not placed. Right-click a tile to remove the sample. */
class SampleShelf : public juce::Component
{
public:
    explicit SampleShelf (f13ld::SamplePool& pool);
    ~SampleShelf() override;

    void setTheme (const Theme& t);

    /** Call after the pool changed. */
    void refresh();

    /** SLICE: files dropped from now on are cut at their attacks. */
    bool isSliceMode() const noexcept { return sliceToggle.getToggleState(); }
    /** Samples still loading in the background (shown in the header). */
    void setPending (int count);

    /** Asked to add files (right-click on the shelf). */
    std::function<void()> onAddFiles;

    void mouseUp (const juce::MouseEvent& e) override;

    /** Asked to remove a sample (the owner removes its players and frees it safely). */
    std::function<void (int slot)> onRemove;

    void paint (juce::Graphics& g) override;
    void resized() override;

    static constexpr int preferredWidth = 112;

private:
    class Tile;
    class Content;

    f13ld::SamplePool& pool;
    Theme theme = allThemes()[0];

    juce::Viewport viewport;
    juce::TextButton sliceToggle { "SLICE" }, sortToggle { "A-Z" };
    int pending = 0;
    std::unique_ptr<Content> content;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (SampleShelf)
};

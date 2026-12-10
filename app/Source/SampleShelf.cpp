#include "SampleShelf.h"

#include <algorithm>

namespace
{
    constexpr int tileSize = 72;
    constexpr int tileGap = 10;
    constexpr int headerHeight = 60;

    juce::String describe (const f13ld::SampleData& s)
    {
        juce::String t = juce::String::fromUTF8 (s.name.c_str()) + "  (" + juce::String (s.durationSeconds(), 2) + " s)";
        t << "\nBrightness " << juce::roundToInt (s.brightnessHz) << " Hz";
        t << ",  loudness " << juce::String (s.loudnessDb, 1) << " dB";
        t << ",  " << (s.noisiness > 0.3 ? "noisy" : (s.noisiness > 0.1 ? "mixed" : "tonal"));
        if (s.sliceEnd > s.sliceStart)
            t << "\nSlice " << juce::String (s.sliceStart, 2) << " - " << juce::String (s.sliceEnd, 2) << " s";
        t << "\nDrag into the field";
        return t;
    }
}

//==============================================================================
class SampleShelf::Tile : public juce::Component,
                          public juce::SettableTooltipClient
{
public:
    Tile (SampleShelf& s, int slotIndex, const f13ld::SampleData* sample)
        : shelf (s), slot (slotIndex), sigil (makeSigil (sample)),
          name (sample != nullptr ? juce::String::fromUTF8 (sample->name.c_str()) : juce::String())
    {
        if (sample != nullptr)
            setTooltip (describe (*sample));
        setMouseCursor (juce::MouseCursor::DraggingHandCursor);
    }

    void paint (juce::Graphics& g) override
    {
        const auto& t = shelf.theme;
        auto box = getLocalBounds().toFloat().removeFromTop (static_cast<float> (tileSize - 14)).withSizeKeepingCentre (46.0f, 46.0f);

        g.setColour (hover ? t.ink.withAlpha (0.14f) : t.ink.withAlpha (0.05f));
        g.fillRect (box);
        g.setColour (t.ink);
        g.drawRect (box, 1.0f);

        const auto c = box.getCentre();
        g.strokePath (sigil, juce::PathStrokeType (1.1f), juce::AffineTransform::scale (box.getWidth() * 0.4f).translated (c.x, c.y));

        g.setColour (t.quiet);
        g.setFont (juce::FontOptions (10.0f));
        g.drawText (name, getLocalBounds().removeFromBottom (14), juce::Justification::centred, true);
    }

    void mouseEnter (const juce::MouseEvent&) override { hover = true; repaint(); }
    void mouseExit (const juce::MouseEvent&) override  { hover = false; repaint(); }

    void mouseDown (const juce::MouseEvent& e) override
    {
        if (e.mods.isPopupMenu())
        {
            juce::PopupMenu menu;
            menu.addItem (1, "Remove from shelf");
            juce::Component::SafePointer<Tile> safe (this);
            menu.showMenuAsync (juce::PopupMenu::Options(), [safe] (int r)
            {
                if (safe != nullptr && r == 1 && safe->shelf.onRemove)
                    safe->shelf.onRemove (safe->slot); // the shelf is rebuilt: do not touch `safe` after this
            });
        }
    }

    void mouseDrag (const juce::MouseEvent& e) override
    {
        if (e.mods.isPopupMenu() || e.getDistanceFromDragStart() < 4)
            return;

        if (auto* container = juce::DragAndDropContainer::findParentDragContainerFor (this))
            if (! container->isDragAndDropActive())
                container->startDragging ("pool:" + juce::String (slot), this);
    }

private:
    SampleShelf& shelf;
    const int slot;
    juce::Path sigil;
    juce::String name;
    bool hover = false;
};

//==============================================================================
class SampleShelf::Content : public juce::Component
{
public:
    std::vector<std::unique_ptr<Tile>> tiles;

    void resized() override
    {
        int y = tileGap;
        for (auto& t : tiles)
        {
            t->setBounds ((getWidth() - tileSize) / 2, y, tileSize, tileSize);
            y += tileSize + tileGap;
        }
    }
};

//==============================================================================
SampleShelf::SampleShelf (f13ld::SamplePool& p) : pool (p), content (std::make_unique<Content>())
{
    viewport.setViewedComponent (content.get(), false);
    content->addMouseListener (this, false);   // right-click anywhere on the shelf
    viewport.addMouseListener (this, false);

    for (auto* b : { &sliceToggle, &sortToggle })
    {
        b->setClickingTogglesState (true);
        addAndMakeVisible (b);
    }
    sliceToggle.setTooltip ("SLICE on: files you drop are cut at their attacks into several samples");
    sortToggle.setTooltip ("Sort the shelf by name (A-Z), or by tone from dark to bright (TONE)");
    sortToggle.onClick = [this]
    {
        sortToggle.setButtonText (sortToggle.getToggleState() ? "TONE" : "A-Z");
        refresh();
    };
    viewport.setScrollBarsShown (true, false);
    viewport.setScrollBarThickness (6);
    addAndMakeVisible (viewport);
}

SampleShelf::~SampleShelf()
{
    viewport.setViewedComponent (nullptr, false);
}

void SampleShelf::setTheme (const Theme& t)
{
    theme = t;
    repaint();
    content->repaint();
}

void SampleShelf::refresh()
{
    for (auto& t : content->tiles)
        content->removeChildComponent (t.get());
    content->tiles.clear();

    std::vector<int> order;
    for (int slot = 0; slot < pool.size(); ++slot)
        if (pool.get (slot) != nullptr)
            order.push_back (slot);

    // By brightness (dark to bright), or by name: a simple timbre map.
    const bool byBrightness = sortToggle.getToggleState();
    std::stable_sort (order.begin(), order.end(), [this, byBrightness] (int a, int b)
    {
        const auto* sa = pool.get (a);
        const auto* sb = pool.get (b);
        return byBrightness ? sa->brightnessHz < sb->brightnessHz : sa->name < sb->name;
    });

    for (int slot : order)
    {
        auto tile = std::make_unique<Tile> (*this, slot, pool.get (slot));
        content->addAndMakeVisible (*tile);
        content->tiles.push_back (std::move (tile));
    }

    resized();
    repaint();
}

void SampleShelf::mouseUp (const juce::MouseEvent& e)
{
    if (! e.mods.isPopupMenu())
        return;

    juce::PopupMenu menu;
    menu.addItem (1, "Add samples...");
    menu.addItem (2, "Cut files at their attacks (SLICE)", true, isSliceMode());

    juce::Component::SafePointer<SampleShelf> safe (this);
    menu.showMenuAsync (juce::PopupMenu::Options(), [safe] (int r)
    {
        if (safe == nullptr)
            return;
        if (r == 1 && safe->onAddFiles)
            safe->onAddFiles();
        if (r == 2)
            safe->sliceToggle.setToggleState (! safe->isSliceMode(), juce::sendNotification);
    });
}

void SampleShelf::setPending (int count)
{
    if (count != pending)
    {
        pending = count;
        repaint();
    }
}

void SampleShelf::resized()
{
    auto r = getLocalBounds();
    auto header = r.removeFromTop (headerHeight).reduced (6, 0);
    header.removeFromTop (30);
    sliceToggle.setBounds (header.removeFromLeft (header.getWidth() / 2).reduced (1, 4));
    sortToggle.setBounds (header.reduced (1, 4));
    viewport.setBounds (r);

    const int count = static_cast<int> (content->tiles.size());
    content->setSize (viewport.getWidth() - viewport.getScrollBarThickness(), tileGap + count * (tileSize + tileGap));
    content->resized(); // lay out new tiles even when the size did not change
}

void SampleShelf::paint (juce::Graphics& g)
{
    g.fillAll (theme.background);

    auto header = getLocalBounds().removeFromTop (30).reduced (10, 0);
    g.setColour (theme.ink);
    g.setFont (juce::FontOptions (11.0f, juce::Font::bold));
    g.drawText ("SAMPLES", header, juce::Justification::centredLeft);
    g.setColour (theme.quiet);
    g.setFont (juce::FontOptions (11.0f));
    g.drawText (pending > 0 ? "+" + juce::String (pending) + "..." : juce::String (content->tiles.size()),
                header, juce::Justification::centredRight);

    if (content->tiles.empty())
    {
        g.setColour (theme.quiet);
        g.setFont (juce::FontOptions (11.0f));
        g.drawFittedText ("Drop audio files or a folder here", getLocalBounds().reduced (10).withTrimmedTop (headerHeight),
                          juce::Justification::centredTop, 4);
    }

    g.setColour (theme.grid);
    g.drawVerticalLine (getWidth() - 1, 0.0f, static_cast<float> (getHeight()));
}

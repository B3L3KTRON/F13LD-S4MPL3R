#include "SampleShelf.h"

namespace
{
    constexpr int tileSize = 72;
    constexpr int tileGap = 10;
    constexpr int headerHeight = 34;
}

//==============================================================================
class SampleShelf::Tile : public juce::Component,
                          public juce::SettableTooltipClient
{
public:
    Tile (SampleShelf& s, int slotIndex, const f13ld::SampleData* sample)
        : shelf (s), slot (slotIndex), sigil (makeSigil (sample)),
          name (sample != nullptr ? juce::String::fromUTF8 (sample->name.c_str()) : juce::String()),
          seconds (sample != nullptr ? sample->durationSeconds() : 0.0)
    {
        setTooltip (name + "  (" + juce::String (seconds, 1) + " s)\nDrag into the field");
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
    double seconds;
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

    for (int slot = 0; slot < pool.size(); ++slot)
        if (const auto* sample = pool.get (slot))
        {
            auto tile = std::make_unique<Tile> (*this, slot, sample);
            content->addAndMakeVisible (*tile);
            content->tiles.push_back (std::move (tile));
        }

    resized();
    repaint();
}

void SampleShelf::resized()
{
    auto r = getLocalBounds();
    r.removeFromTop (headerHeight);
    viewport.setBounds (r);

    const int count = static_cast<int> (content->tiles.size());
    content->setSize (viewport.getWidth() - viewport.getScrollBarThickness(), tileGap + count * (tileSize + tileGap));
}

void SampleShelf::paint (juce::Graphics& g)
{
    g.fillAll (theme.background);

    auto header = getLocalBounds().removeFromTop (headerHeight).reduced (10, 0);
    g.setColour (theme.ink);
    g.setFont (juce::FontOptions (11.0f, juce::Font::bold));
    g.drawText ("SAMPLES", header, juce::Justification::centredLeft);
    g.setColour (theme.quiet);
    g.setFont (juce::FontOptions (11.0f));
    g.drawText (juce::String (content->tiles.size()), header, juce::Justification::centredRight);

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

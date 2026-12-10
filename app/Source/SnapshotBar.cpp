#include "SnapshotBar.h"

SnapshotBar::SnapshotBar()
{
    setTooltip ("Snapshots: click empty = store, click = recall, Shift-click = overwrite, "
                "Alt-click = clear, right-click = morph time. Keys 1-8 recall.");
}

void SnapshotBar::setStored (int slot, bool isStored)
{
    if (slot >= 0 && slot < slots)
    {
        stored[static_cast<std::size_t> (slot)] = isStored;
        repaint();
    }
}

juce::Rectangle<float> SnapshotBar::cell (int slot) const
{
    const float w = static_cast<float> (getWidth()) / slots;
    return juce::Rectangle<float> (w * static_cast<float> (slot), 0.0f, w, static_cast<float> (getHeight())).reduced (2.0f, 6.0f);
}

int SnapshotBar::slotAt (juce::Point<float> p) const
{
    for (int i = 0; i < slots; ++i)
        if (cell (i).contains (p))
            return i;
    return -1;
}

void SnapshotBar::paint (juce::Graphics& g)
{
    g.setFont (juce::FontOptions (11.0f));

    for (int i = 0; i < slots; ++i)
    {
        auto r = cell (i);
        const bool isStored = stored[static_cast<std::size_t> (i)];

        g.setColour (isStored ? theme.ink.withAlpha (0.16f) : theme.background);
        g.fillRect (r);
        g.setColour (i == active ? theme.accent : (isStored ? theme.ink : theme.quiet));
        g.drawRect (r, i == active ? 1.6f : 1.0f);

        g.setColour (isStored ? theme.ink : theme.quiet);
        g.drawText (juce::String (i + 1), r, juce::Justification::centred);

        if (i == active && morphProgress < 1.0f)
        {
            g.setColour (theme.accent);
            g.fillRect (r.removeFromBottom (2.0f).withWidth (r.getWidth() * morphProgress));
        }
    }
}

void SnapshotBar::mouseUp (const juce::MouseEvent& e)
{
    if (e.mods.isPopupMenu())
    {
        showMenu();
        return;
    }

    const int slot = slotAt (e.position);
    if (slot < 0)
        return;

    const bool isStored = stored[static_cast<std::size_t> (slot)];

    if (e.mods.isAltDown())
    {
        if (onClear) onClear (slot);
    }
    else if (e.mods.isShiftDown() || ! isStored)
    {
        if (onStore) onStore (slot);
    }
    else if (onRecall)
    {
        onRecall (slot);
    }
}

void SnapshotBar::showMenu()
{
    juce::PopupMenu morph;
    for (double s : { 0.0, 1.0, 2.0, 4.0, 8.0, 16.0 })
        morph.addItem (100 + static_cast<int> (s), s < 0.5 ? juce::String ("Jump (no morph)") : juce::String (s, 0) + " s",
                       true, std::abs (morphSeconds - s) < 1.0e-6);

    juce::PopupMenu menu;
    menu.addSubMenu ("Morph time", morph);
    menu.addItem (1, "Mutate on recall", true, mutateOnRecall);

    juce::Component::SafePointer<SnapshotBar> safe (this);
    menu.showMenuAsync (juce::PopupMenu::Options(), [safe] (int r)
    {
        if (safe == nullptr || r == 0)
            return;

        if (r == 1) safe->mutateOnRecall = ! safe->mutateOnRecall;
        if (r >= 100) safe->morphSeconds = r - 100;
        if (safe->onSettingsChanged) safe->onSettingsChanged();
    });
}

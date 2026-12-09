#include "FieldView.h"

#include <cmath>

namespace
{
    constexpr int divisions[] { 2, 4, 8, 16, 32 };

    juce::String divisionLabel (int division) { return "1/" + juce::String (division); }

    // Menu item IDs
    enum MenuIds
    {
        addClockBase = 100,      // + division
        clockDivisionBase = 200, // + division
        euclidOff = 300, euclid38, euclid516, euclid716, euclid1116,
        probabilityBase = 400,   // + percent
        speedHalf = 500, speedOne, speedTwo, speedQuarter,
        changeNever = 600, changeRare, changeSometimes, changeOften,
        addZoneBase = 700,       // + FxType
        zoneTypeBase = 720,      // + FxType
        zoneDepthBase = 740,     // + percent
        removeItem = 900
    };
}

FieldView::FieldView (f13ld::FieldModel& f, f13ld::Engine& e, f13ld::SamplePool& p)
    : field (f), engine (e), pool (p)
{
    setOpaque (true);
}

void FieldView::setTheme (const Theme& t)
{
    theme = t;
    repaint();
}

juce::Rectangle<float> FieldView::fieldArea() const
{
    return getLocalBounds().toFloat().reduced (playerSize * 0.6f);
}

juce::Point<double> FieldView::toField (juce::Point<float> p) const
{
    const auto a = fieldArea();
    return { juce::jlimit (0.0, 1.0, static_cast<double> ((p.x - a.getX()) / a.getWidth())),
             juce::jlimit (0.0, 1.0, static_cast<double> ((p.y - a.getY()) / a.getHeight())) };
}

juce::Point<float> FieldView::toScreen (double x, double y) const
{
    const auto a = fieldArea();
    return { a.getX() + static_cast<float> (x) * a.getWidth(), a.getY() + static_cast<float> (y) * a.getHeight() };
}

float FieldView::reachPixels (double radius) const
{
    return static_cast<float> (radius) * fieldArea().getHeight();
}

FieldView::Hit FieldView::hitAt (juce::Point<float> p) const
{
    // Centre markers first: clocks, then zones, then players.
    for (const auto& k : field.getClocks())
        if (toScreen (k.x, k.y).getDistanceFrom (p) < clockSize)
            return { Hit::Kind::clock, k.id };

    for (const auto& z : field.getZones())
        if (toScreen (z.x, z.y).getDistanceFrom (p) < zoneMarkerSize + 4.0f)
            return { Hit::Kind::zone, z.id };

    const auto& players = field.getPlayers();
    for (auto it = players.rbegin(); it != players.rend(); ++it)
    {
        const auto c = toScreen (it->x, it->y);
        if (juce::Rectangle<float> (playerSize, playerSize).withCentre (c).contains (p))
            return { Hit::Kind::player, it->id };
    }

    // Then the edges of the circles, to resize them.
    for (const auto& k : field.getClocks())
        if (std::abs (toScreen (k.x, k.y).getDistanceFrom (p) - reachPixels (k.radius)) < ringGrab)
            return { Hit::Kind::clockRing, k.id };

    for (const auto& z : field.getZones())
        if (std::abs (toScreen (z.x, z.y).getDistanceFrom (p) - reachPixels (z.radius)) < ringGrab)
            return { Hit::Kind::zoneRing, z.id };

    return {};
}

const juce::Path& FieldView::sigilFor (const f13ld::SampleData* sample)
{
    if (auto it = sigils.find (sample); it != sigils.end())
        return it->second;

    return sigils.emplace (sample, makeSigil (sample)).first->second;
}

void FieldView::resized()
{
    const auto a = fieldArea();
    if (a.getHeight() > 0.0f)
        field.setAspectRatio (static_cast<double> (a.getWidth() / a.getHeight()));
}

void FieldView::paintBackground (juce::Graphics& g)
{
    const auto bounds = getLocalBounds().toFloat();
    const auto area = fieldArea();

    if (theme.name == "Sigils")
    {
        // Manuscript paper: a quiet grid of squares, every fourth column a
        // little stronger, like the columns of a vertical writing sheet.
        g.fillAll (theme.background);
        const float cell = 24.0f;
        int column = 0;
        for (float x = std::fmod (area.getX(), cell); x < bounds.getRight(); x += cell, ++column)
        {
            g.setColour (theme.grid.withAlpha (column % 4 == 0 ? 0.9f : 0.45f));
            g.drawVerticalLine (juce::roundToInt (x), bounds.getY(), bounds.getBottom());
        }
        g.setColour (theme.grid.withAlpha (0.45f));
        for (float y = std::fmod (area.getY(), cell); y < bounds.getBottom(); y += cell)
            g.drawHorizontalLine (juce::roundToInt (y), bounds.getX(), bounds.getRight());

        // A single red margin rule, like the edge of a seal.
        g.setColour (theme.accent.withAlpha (0.35f));
        g.drawVerticalLine (juce::roundToInt (bounds.getRight() - 18.0f), bounds.getY(), bounds.getBottom());
    }
    else if (theme.name == "Instrument panel")
    {
        // Oscilloscope screen: glow in the centre, graticule, scan lines.
        g.setGradientFill (juce::ColourGradient (theme.grid.brighter (0.35f), bounds.getCentre(),
                                                 theme.background, bounds.getTopLeft(), true));
        g.fillAll();

        g.setColour (theme.ink.withAlpha (0.07f));
        for (int i = 0; i <= 10; ++i)
            g.drawVerticalLine (juce::roundToInt (area.getX() + area.getWidth() * static_cast<float> (i) / 10.0f), area.getY(), area.getBottom());
        for (int j = 0; j <= 8; ++j)
            g.drawHorizontalLine (juce::roundToInt (area.getY() + area.getHeight() * static_cast<float> (j) / 8.0f), area.getX(), area.getRight());

        // Fine ticks along the centre axes
        g.setColour (theme.ink.withAlpha (0.16f));
        const auto c = area.getCentre();
        for (int i = 0; i <= 50; ++i)
        {
            const float x = area.getX() + area.getWidth() * static_cast<float> (i) / 50.0f;
            g.drawVerticalLine (juce::roundToInt (x), c.y - 3.0f, c.y + 3.0f);
        }
        for (int j = 0; j <= 40; ++j)
        {
            const float y = area.getY() + area.getHeight() * static_cast<float> (j) / 40.0f;
            g.drawHorizontalLine (juce::roundToInt (y), c.x - 3.0f, c.x + 3.0f);
        }

        g.setColour (juce::Colours::black.withAlpha (0.22f));
        for (int y = 0; y < getHeight(); y += 3)
            g.drawHorizontalLine (y, bounds.getX(), bounds.getRight());
    }
    else
    {
        // Thermal map: every sounding player warms the field around it.
        g.fillAll (theme.background);
        for (const auto& p : field.getPlayers())
        {
            const float activity = smoothedPeaks[static_cast<std::size_t> (p.id)];
            if (activity < 0.002f)
                continue;

            const auto c = toScreen (p.x, p.y);
            const float radius = 70.0f + 260.0f * juce::jmin (1.0f, std::sqrt (activity));
            g.setGradientFill (juce::ColourGradient (heat (std::sqrt (activity) * 1.4f).withAlpha (0.35f), c,
                                                     theme.background.withAlpha (0.0f), c.translated (radius, 0.0f), true));
            g.fillEllipse (juce::Rectangle<float> (radius * 2.0f, radius * 2.0f).withCentre (c));
        }
    }
}

void FieldView::drawLink (juce::Graphics& g, const f13ld::FieldModel::Link& link)
{
    const auto* a = field.findPlayer (link.a);
    const auto* b = field.findPlayer (link.b);
    if (a == nullptr || b == nullptr)
        return;

    const juce::Line<float> line (toScreen (a->x, a->y), toScreen (b->x, b->y));
    g.setColour (theme.link.withAlpha (0.85f));

    switch (link.type)
    {
        case f13ld::LinkType::syncPosition: // one firm line
            g.drawLine (line, 1.6f);
            break;

        case f13ld::LinkType::syncLoop:     // two rails
        {
            const auto n = juce::Point<float> (-(line.getEndY() - line.getStartY()), line.getEndX() - line.getStartX())
                               / juce::jmax (1.0f, line.getLength()) * 2.5f;
            g.drawLine (juce::Line<float> (line.getStart() + n, line.getEnd() + n), 1.0f);
            g.drawLine (juce::Line<float> (line.getStart() - n, line.getEnd() - n), 1.0f);
            break;
        }

        case f13ld::LinkType::jump:         // broken line
        {
            const float dashes[] { 3.0f, 5.0f };
            g.drawDashedLine (line, dashes, 2, 1.4f);
            break;
        }
    }
}

void FieldView::drawLegend (juce::Graphics& g)
{
    auto box = getLocalBounds().toFloat().removeFromBottom (22.0f).removeFromLeft (360.0f).translated (12.0f, -6.0f);
    g.setFont (juce::FontOptions (10.5f));

    auto item = [&] (f13ld::LinkType type, const juce::String& text)
    {
        auto cell = box.removeFromLeft (118.0f);
        const auto sample = cell.removeFromLeft (26.0f).reduced (2.0f, 0.0f);
        const juce::Line<float> line (sample.getX(), sample.getCentreY(), sample.getRight(), sample.getCentreY());
        g.setColour (theme.link.withAlpha (0.85f));

        if (type == f13ld::LinkType::syncPosition)
            g.drawLine (line, 1.6f);
        else if (type == f13ld::LinkType::syncLoop)
        {
            g.drawLine (line.getStartX(), line.getStartY() - 2.5f, line.getEndX(), line.getEndY() - 2.5f, 1.0f);
            g.drawLine (line.getStartX(), line.getStartY() + 2.5f, line.getEndX(), line.getEndY() + 2.5f, 1.0f);
        }
        else
        {
            const float dashes[] { 3.0f, 5.0f };
            g.drawDashedLine (line, dashes, 2, 1.4f);
        }

        g.setColour (theme.ink.withAlpha (0.6f));
        g.drawText (text, cell.withTrimmedLeft (4.0f), juce::Justification::centredLeft);
    };

    item (f13ld::LinkType::syncPosition, "sync position");
    item (f13ld::LinkType::syncLoop, "sync loop");
    item (f13ld::LinkType::jump, "jump");
}

void FieldView::paint (juce::Graphics& g)
{
    // Meter smoothing first: the thermal background uses it.
    for (const auto& p : field.getPlayers())
    {
        auto& level = smoothedPeaks[static_cast<std::size_t> (p.id)];
        level = juce::jmax (engine.playerPeak (p.id), level * 0.85f);
    }

    paintBackground (g);

    // Clock links: thin and quiet; player links: the composition, so stronger.
    for (const auto& p : field.getPlayers())
    {
        if (const auto* k = field.findClock (field.clockFor (p)))
        {
            g.setColour (theme.quiet.withAlpha (0.5f));
            g.drawLine (juce::Line<float> (toScreen (p.x, p.y), toScreen (k->x, k->y)), 0.8f);
        }
    }

    for (const auto& z : field.getZones())
        drawZone (g, z);

    for (const auto& link : field.getLinks())
        drawLink (g, link);

    for (const auto& k : field.getClocks())
        drawClock (g, k);

    for (const auto& p : field.getPlayers())
        drawPlayer (g, p);

    if (field.getPlayers().empty())
    {
        g.setColour (theme.quiet);
        g.setFont (juce::FontOptions (14.0f));
        g.drawFittedText (juce::String::fromUTF8 ("Drop audio files here  \xc2\xb7  double-click for a clock  \xc2\xb7  RND for a new field"),
                          getLocalBounds().reduced (40), juce::Justification::centred, 2);
    }
    else
    {
        drawLegend (g);
    }
}

void FieldView::drawZone (juce::Graphics& g, const f13ld::FieldModel::ZoneObject& z)
{
    const auto c = toScreen (z.x, z.y);
    const float r = reachPixels (z.radius);

    // Fill fades toward the edge, like the effect itself.
    g.setGradientFill (juce::ColourGradient (theme.link.withAlpha (0.16f * static_cast<float> (z.amount)), c,
                                             theme.link.withAlpha (0.0f), c.translated (r, 0.0f), true));
    g.fillEllipse (juce::Rectangle<float> (r * 2.0f, r * 2.0f).withCentre (c));

    juce::Path ring;
    ring.addEllipse (juce::Rectangle<float> (r * 2.0f, r * 2.0f).withCentre (c));
    juce::Path dashed;
    const float dashes[] { 6.0f, 5.0f };
    juce::PathStrokeType (1.0f).createDashedStroke (dashed, ring, dashes, 2);
    g.setColour (theme.link.withAlpha (0.6f));
    g.fillPath (dashed);

    // Marker: a square with the effect's symbol
    const auto box = juce::Rectangle<float> (zoneMarkerSize * 2.0f, zoneMarkerSize * 2.0f).withCentre (c);
    g.setColour (theme.background.withAlpha (0.85f));
    g.fillRect (box);
    g.setColour (theme.link);
    g.drawRect (box, 1.2f);
    g.strokePath (fxSymbol (z.type), juce::PathStrokeType (1.4f),
                  juce::RectanglePlacement (juce::RectanglePlacement::centred)
                      .getTransformToFit ({ 0.0f, 0.0f, 1.0f, 1.0f }, box.reduced (6.0f)));

    g.setColour (theme.ink);
    g.setFont (juce::FontOptions (11.0f));
    juce::String label = fxName (z.type).toUpperCase();
    if (z.amount < 0.999)
        label << "  " << juce::roundToInt (z.amount * 100.0) << "%";
    g.drawText (label, juce::Rectangle<float> (140.0f, 14.0f).withCentre ({ c.x, box.getBottom() + 10.0f }),
                juce::Justification::centred);
}

void FieldView::drawClock (juce::Graphics& g, const f13ld::FieldModel::ClockObject& k)
{
    const auto c = toScreen (k.x, k.y);
    const auto area = fieldArea();
    const float rx = static_cast<float> (k.radius) * area.getHeight();
    const float ry = rx;

    // Reach: measured in units of the field height, so it is a true circle.
    g.setColour (theme.accent.withAlpha (0.07f));
    g.fillEllipse (c.x - rx, c.y - ry, rx * 2.0f, ry * 2.0f);
    g.setColour (theme.accent.withAlpha (0.35f));
    g.drawEllipse (c.x - rx, c.y - ry, rx * 2.0f, ry * 2.0f, 1.0f);

    // Pulse on the beat
    const double beat = engine.beatPosition();
    const double stepBeats = 4.0 / k.division;
    const auto phase = static_cast<float> (std::fmod (beat, stepBeats) / stepBeats);
    const float pulse = engine.isPlaying() ? 1.0f - phase : 0.0f;

    juce::Path diamond;
    const float s = clockSize * 0.5f + 3.0f * pulse;
    diamond.addQuadrilateral (c.x, c.y - s, c.x + s, c.y, c.x, c.y + s, c.x - s, c.y);
    g.setColour (theme.accent);
    g.fillPath (diamond);

    g.setColour (theme.ink);
    g.setFont (juce::FontOptions (11.0f));
    juce::String label = divisionLabel (k.division);
    if (k.steps > 1)
        label << "  E(" << k.hits << "," << k.steps << ")";
    if (k.probability < 0.999)
        label << "  " << juce::roundToInt (k.probability * 100.0) << "%";
    g.drawText (label, juce::Rectangle<float> (120.0f, 14.0f).withCentre ({ c.x, c.y + s + 12.0f }),
                juce::Justification::centred);
}

void FieldView::drawPlayer (juce::Graphics& g, const f13ld::FieldModel::PlayerObject& p)
{
    const auto c = toScreen (p.x, p.y);
    const auto box = juce::Rectangle<float> (playerSize, playerSize).withCentre (c);

    const float level = smoothedPeaks[static_cast<std::size_t> (p.id)];
    const float activity = juce::jlimit (0.0f, 1.0f, std::sqrt (level) * 1.6f);

    const bool thermal = theme.name == "Thermal map";
    const auto fill = thermal ? heat (activity) : theme.ink.withAlpha (0.08f + 0.5f * activity);

    g.setColour (fill);
    g.fillRect (box);
    g.setColour (theme.ink);
    g.drawRect (box, 1.0f);

    const auto* sample = pool.get (p.sampleSlot);
    const auto& sigil = sigilFor (sample);
    const float scale = playerSize * 0.4f;
    g.setColour (thermal ? theme.background : theme.ink);
    g.strokePath (sigil, juce::PathStrokeType (1.2f),
                  juce::AffineTransform::scale (scale).translated (c.x, c.y));

    if (sample != nullptr)
    {
        g.setColour (theme.quiet);
        g.setFont (juce::FontOptions (10.0f));
        g.drawText (juce::String (sample->name).substring (0, 14),
                    juce::Rectangle<float> (90.0f, 12.0f).withCentre ({ c.x, box.getBottom() + 9.0f }),
                    juce::Justification::centred);
    }
}

void FieldView::mouseDown (const juce::MouseEvent& e)
{
    const auto hit = hitAt (e.position);

    if (e.mods.isPopupMenu())
    {
        switch (hit.kind)
        {
            case Hit::Kind::player:    showPlayerMenu (hit.id); break;
            case Hit::Kind::clock:
            case Hit::Kind::clockRing: showClockMenu (hit.id); break;
            case Hit::Kind::zone:
            case Hit::Kind::zoneRing:  showZoneMenu (hit.id); break;
            case Hit::Kind::none:      showEmptyMenu (toField (e.position)); break;
        }
        return;
    }

    dragging = hit;
}

void FieldView::mouseDrag (const juce::MouseEvent& e)
{
    const auto pos = toField (e.position);
    const double heightPx = static_cast<double> (fieldArea().getHeight());

    switch (dragging.kind)
    {
        case Hit::Kind::player: field.movePlayer (dragging.id, pos.x, pos.y); break;
        case Hit::Kind::clock:  field.moveClock (dragging.id, pos.x, pos.y); break;
        case Hit::Kind::zone:   field.moveZone (dragging.id, pos.x, pos.y); break;

        case Hit::Kind::clockRing:
            if (const auto* k = field.findClock (dragging.id))
                field.setClockRadius (dragging.id, static_cast<double> (toScreen (k->x, k->y).getDistanceFrom (e.position)) / heightPx);
            break;

        case Hit::Kind::zoneRing:
            if (const auto* z = field.findZone (dragging.id))
                field.setZoneRadius (dragging.id, static_cast<double> (toScreen (z->x, z->y).getDistanceFrom (e.position)) / heightPx);
            break;

        case Hit::Kind::none:
            return;
    }

    repaint();
}

void FieldView::mouseMove (const juce::MouseEvent& e)
{
    switch (hitAt (e.position).kind)
    {
        case Hit::Kind::clockRing:
        case Hit::Kind::zoneRing: setMouseCursor (juce::MouseCursor::UpDownLeftRightResizeCursor); break;
        case Hit::Kind::none:     setMouseCursor (juce::MouseCursor::NormalCursor); break;
        case Hit::Kind::player:
        case Hit::Kind::clock:
        case Hit::Kind::zone:     setMouseCursor (juce::MouseCursor::DraggingHandCursor); break;
    }
}

void FieldView::mouseUp (const juce::MouseEvent& e)
{
    // Dragging a player off the field removes it.
    if (dragging.kind == Hit::Kind::player && ! getLocalBounds().toFloat().contains (e.position))
        field.removePlayer (dragging.id);

    dragging = {};
    repaint();
}

void FieldView::mouseDoubleClick (const juce::MouseEvent& e)
{
    if (hitAt (e.position).kind == Hit::Kind::none)
    {
        const auto pos = toField (e.position);
        field.addClock (pos.x, pos.y, 8);
        repaint();
    }
}

void FieldView::mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& wheel)
{
    const auto hit = hitAt (e.position);
    const double delta = static_cast<double> (wheel.deltaY) * 0.08;

    if (hit.kind == Hit::Kind::clock || hit.kind == Hit::Kind::clockRing)
    {
        if (const auto* k = field.findClock (hit.id))
            field.setClockRadius (hit.id, k->radius + delta);
    }
    else if (hit.kind == Hit::Kind::zone || hit.kind == Hit::Kind::zoneRing)
    {
        if (const auto* z = field.findZone (hit.id))
            field.setZoneRadius (hit.id, z->radius + delta);
    }

    repaint();
}

bool FieldView::isInterestedInDragSource (const SourceDetails& details)
{
    return details.description.toString().startsWith ("pool:");
}

void FieldView::itemDropped (const SourceDetails& details)
{
    const int slot = details.description.toString().fromFirstOccurrenceOf ("pool:", false, false).getIntValue();
    const auto pos = toField (details.localPosition.toFloat());
    field.addPlayer (pos.x, pos.y, slot);
    repaint();
}

void FieldView::showEmptyMenu (juce::Point<double> at)
{
    juce::PopupMenu clocks;
    for (int d : divisions)
        clocks.addItem (addClockBase + d, divisionLabel (d));

    juce::PopupMenu zones;
    for (int t = 0; t < f13ld::fxCount; ++t)
        zones.addItem (addZoneBase + t, fxName (static_cast<f13ld::FxType> (t)));

    juce::PopupMenu menu;
    menu.addSubMenu ("Add clock", clocks);
    menu.addSubMenu ("Add effect zone", zones);

    juce::Component::SafePointer<FieldView> safe (this);
    menu.showMenuAsync (juce::PopupMenu::Options(), [safe, at] (int result)
    {
        if (safe == nullptr)
            return;

        if (result >= addClockBase && result <= addClockBase + 32)
            safe->field.addClock (at.x, at.y, result - addClockBase);
        else if (result >= addZoneBase && result < addZoneBase + f13ld::fxCount)
            safe->field.addZone (at.x, at.y, static_cast<f13ld::FxType> (result - addZoneBase));

        safe->repaint();
    });
}

void FieldView::showClockMenu (int id)
{
    const auto* k = field.findClock (id);
    if (k == nullptr)
        return;

    juce::PopupMenu division;
    for (int d : divisions)
        division.addItem (clockDivisionBase + d, divisionLabel (d), true, k->division == d);

    juce::PopupMenu euclid;
    euclid.addItem (euclidOff, "Every step", true, k->steps <= 1);
    euclid.addItem (euclid38, "E(3,8)", true, k->steps == 8 && k->hits == 3);
    euclid.addItem (euclid516, "E(5,16)", true, k->steps == 16 && k->hits == 5);
    euclid.addItem (euclid716, "E(7,16)", true, k->steps == 16 && k->hits == 7);
    euclid.addItem (euclid1116, "E(11,16)", true, k->steps == 16 && k->hits == 11);

    juce::PopupMenu probability;
    for (int pct : { 100, 75, 50, 25 })
        probability.addItem (probabilityBase + pct, juce::String (pct) + " %", true,
                             juce::roundToInt (k->probability * 100.0) == pct);

    juce::PopupMenu menu;
    menu.addSubMenu ("Division", division);
    menu.addSubMenu ("Pattern", euclid);
    menu.addSubMenu ("Probability", probability);
    menu.addSeparator();
    menu.addItem (removeItem, "Remove clock");

    juce::Component::SafePointer<FieldView> safe (this);
    menu.showMenuAsync (juce::PopupMenu::Options(), [safe, id] (int r)
    {
        if (safe == nullptr || r == 0)
            return;

        auto& f = safe->field;

        if (r == removeItem)                                    f.removeClock (id);
        else if (r >= clockDivisionBase && r <= clockDivisionBase + 32) f.setClockDivision (id, r - clockDivisionBase);
        else if (r == euclidOff)                                f.setClockEuclid (id, 1, 1, 0);
        else if (r == euclid38)                                 f.setClockEuclid (id, 8, 3, 0);
        else if (r == euclid516)                                f.setClockEuclid (id, 16, 5, 0);
        else if (r == euclid716)                                f.setClockEuclid (id, 16, 7, 0);
        else if (r == euclid1116)                               f.setClockEuclid (id, 16, 11, 0);
        else if (r >= probabilityBase && r <= probabilityBase + 100) f.setClockProbability (id, (r - probabilityBase) / 100.0);

        safe->repaint();
    });
}

void FieldView::showZoneMenu (int id)
{
    const auto* z = field.findZone (id);
    if (z == nullptr)
        return;

    juce::PopupMenu type;
    for (int t = 0; t < f13ld::fxCount; ++t)
        type.addItem (zoneTypeBase + t, fxName (static_cast<f13ld::FxType> (t)), true, static_cast<int> (z->type) == t);

    juce::PopupMenu depth;
    for (int pct : { 100, 75, 50, 25 })
        depth.addItem (zoneDepthBase + pct, juce::String (pct) + " %", true, juce::roundToInt (z->amount * 100.0) == pct);

    juce::PopupMenu menu;
    menu.addSubMenu ("Effect", type);
    menu.addSubMenu ("Depth", depth);
    menu.addSeparator();
    menu.addItem (removeItem, "Remove zone");

    juce::Component::SafePointer<FieldView> safe (this);
    menu.showMenuAsync (juce::PopupMenu::Options(), [safe, id] (int r)
    {
        if (safe == nullptr || r == 0)
            return;

        auto& f = safe->field;
        if (r == removeItem)                                           f.removeZone (id);
        else if (r >= zoneTypeBase && r < zoneTypeBase + f13ld::fxCount) f.setZoneType (id, static_cast<f13ld::FxType> (r - zoneTypeBase));
        else if (r >= zoneDepthBase && r <= zoneDepthBase + 100)        f.setZoneAmount (id, (r - zoneDepthBase) / 100.0);
        safe->repaint();
    });
}

void FieldView::showPlayerMenu (int id)
{
    const auto* p = field.findPlayer (id);
    if (p == nullptr)
        return;

    juce::PopupMenu speed;
    speed.addItem (speedQuarter, "1/4x", true, std::abs (p->speed - 0.25) < 1.0e-6);
    speed.addItem (speedHalf, "1/2x", true, std::abs (p->speed - 0.5) < 1.0e-6);
    speed.addItem (speedOne, "1x", true, std::abs (p->speed - 1.0) < 1.0e-6);
    speed.addItem (speedTwo, "2x", true, std::abs (p->speed - 2.0) < 1.0e-6);

    juce::PopupMenu change;
    change.addItem (changeNever, "Never");
    change.addItem (changeRare, "Rarely");
    change.addItem (changeSometimes, "Sometimes");
    change.addItem (changeOften, "Often");

    juce::PopupMenu menu;
    menu.addSubMenu ("Speed", speed);
    menu.addSubMenu ("Swap sample", change);
    menu.addSeparator();
    menu.addItem (removeItem, "Remove player");

    juce::Component::SafePointer<FieldView> safe (this);
    menu.showMenuAsync (juce::PopupMenu::Options(), [safe, id] (int r)
    {
        if (safe == nullptr || r == 0)
            return;

        auto& f = safe->field;
        using FM = f13ld::FieldModel;

        switch (r)
        {
            case removeItem:      f.removePlayer (id); break;
            case speedQuarter:    f.setPlayerSpeed (id, 0.25); break;
            case speedHalf:       f.setPlayerSpeed (id, 0.5); break;
            case speedOne:        f.setPlayerSpeed (id, 1.0); break;
            case speedTwo:        f.setPlayerSpeed (id, 2.0); break;
            case changeNever:     f.setPlayerChangeProbability (id, 0.0); break;
            case changeRare:      f.setPlayerChangeProbability (id, FM::changeProbabilityFromSlider (0.3)); break;
            case changeSometimes: f.setPlayerChangeProbability (id, FM::changeProbabilityFromSlider (0.6)); break;
            case changeOften:     f.setPlayerChangeProbability (id, FM::changeProbabilityFromSlider (0.9)); break;
            default: break;
        }

        safe->repaint();
    });
}

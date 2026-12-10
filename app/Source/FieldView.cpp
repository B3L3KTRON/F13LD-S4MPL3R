#include "FieldView.h"

#include <f13ld/Euclid.h>
#include <f13ld/Sweep.h>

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
        addStepRingBase = 800,   // + division
        addSweepItem = 850,
        stepModeBase = 860,      // + step count (8, 16, 32)
        sweepBarsBase = 900,     // + bars
        sweepTurn = 920, sweepPendulum, sweepClockwise, sweepCounter,
        sweepGateShort = 930, sweepGateMedium, sweepGateLong,
        removeItem = 990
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
    // Step dots first: they are small and sit on top.
    for (const auto& k : field.getClocks())
        if (k.stepMode)
            for (int i = 0; i < k.stepCount; ++i)
                if (stepDotPosition (k, i).getDistanceFrom (p) < 7.0f)
                    return { Hit::Kind::stepDot, k.id, i };

    // Centre markers: clocks, sweeps, zones, then players.
    for (const auto& sw : field.getSweeps())
        if (toScreen (sw.x, sw.y).getDistanceFrom (p) < sweepMarkerSize + 5.0f)
            return { Hit::Kind::sweep, sw.id };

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

    for (const auto& sw : field.getSweeps())
        if (std::abs (toScreen (sw.x, sw.y).getDistanceFrom (p) - reachPixels (sw.radius)) < ringGrab)
            return { Hit::Kind::sweepRing, sw.id };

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

    for (const auto& sw : field.getSweeps())
        drawSweep (g, sw);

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

    if (k.stepMode)
        drawStepRing (g, k, c);

    g.setColour (theme.ink);
    g.setFont (juce::FontOptions (11.0f));
    juce::String label = divisionLabel (k.division);
    if (k.stepMode)
        label << "  " << k.stepCount << " steps";
    else if (k.steps > 1)
        label << "  E(" << k.hits << "," << k.steps << ")";
    if (k.probability < 0.999)
        label << "  " << juce::roundToInt (k.probability * 100.0) << "%";
    const float labelY = k.stepMode ? c.y + stepRingRadius + 16.0f : c.y + s + 12.0f;
    g.drawText (label, juce::Rectangle<float> (140.0f, 14.0f).withCentre ({ c.x, labelY }),
                juce::Justification::centred);
}

juce::Point<float> FieldView::stepDotPosition (const f13ld::FieldModel::ClockObject& k, int step) const
{
    const auto c = toScreen (k.x, k.y);
    const float a = juce::MathConstants<float>::twoPi * static_cast<float> (step) / static_cast<float> (k.stepCount);
    return { c.x + stepRingRadius * std::sin (a), c.y - stepRingRadius * std::cos (a) };
}

void FieldView::drawStepRing (juce::Graphics& g, const f13ld::FieldModel::ClockObject& k, juce::Point<float> c)
{
    g.setColour (theme.quiet.withAlpha (0.35f));
    g.drawEllipse (juce::Rectangle<float> (stepRingRadius * 2.0f, stepRingRadius * 2.0f).withCentre (c), 0.8f);

    const double stepBeats = 4.0 / k.division;
    const auto current = static_cast<int> (static_cast<long long> (std::floor (engine.beatPosition() / stepBeats + 1.0e-9)) % k.stepCount);

    for (int i = 0; i < k.stepCount; ++i)
    {
        const auto& st = k.pattern[static_cast<std::size_t> (i)];
        const auto p = stepDotPosition (k, i);
        const float r = st.on ? 2.5f + 2.5f * static_cast<float> (st.level) : 2.5f;

        // Pitch lock: a tick outward for up, inward for down.
        if (st.on && std::abs (st.semitones) > 0.01)
        {
            const auto dir = (p - c) / stepRingRadius;
            const float len = static_cast<float> (st.semitones) * 1.6f; // 12 semitones = 19 px
            g.setColour (theme.ink.withAlpha (0.7f));
            g.drawLine (juce::Line<float> (p + dir * r, p + dir * (r + len)), 1.2f);
        }

        if (st.on)
        {
            g.setColour (theme.accent.withAlpha (0.35f + 0.65f * static_cast<float> (st.probability) / 100.0f));
            g.fillEllipse (juce::Rectangle<float> (r * 2.0f, r * 2.0f).withCentre (p));
        }
        else
        {
            g.setColour (theme.quiet);
            g.drawEllipse (juce::Rectangle<float> (r * 2.0f, r * 2.0f).withCentre (p), 1.0f);
        }

        if (engine.isPlaying() && i == current)
        {
            g.setColour (theme.ink);
            g.drawEllipse (juce::Rectangle<float> (r * 2.0f + 6.0f, r * 2.0f + 6.0f).withCentre (p), 1.2f);
        }
    }
}

double FieldView::sweepPosition (const f13ld::FieldModel::SweepObject& sw, double beat)
{
    f13ld::Sweep s;
    s.setParams (sw.bars * 4.0, sw.pendulum, sw.clockwise, sw.gateBeats);
    return s.positionAt (beat);
}

void FieldView::drawSweep (juce::Graphics& g, const f13ld::FieldModel::SweepObject& sw)
{
    const auto c = toScreen (sw.x, sw.y);
    const float r = reachPixels (sw.radius);
    const auto disc = juce::Rectangle<float> (r * 2.0f, r * 2.0f).withCentre (c);

    g.setColour (theme.ink.withAlpha (0.35f));
    g.drawEllipse (disc, 1.0f);

    // Radar line with a fading trail behind it.
    const double beat = engine.beatPosition();
    const float twoPi = juce::MathConstants<float>::twoPi;
    const auto now = static_cast<float> (sweepPosition (sw, beat));
    const auto before = static_cast<float> (sweepPosition (sw, beat - 0.04 * sw.bars * 4.0));
    const float angle = now * twoPi;

    float delta = now - before;
    if (! sw.pendulum)
        delta = sw.clockwise ? std::fmod (delta + 1.0f, 1.0f) : -std::fmod (-delta + 1.0f, 1.0f);
    const float trail = juce::jlimit (-0.12f, 0.12f, delta * 3.0f);

    for (int i = 0; i < 8; ++i)
    {
        const float a0 = angle - trail * twoPi * static_cast<float> (i + 1) / 8.0f;
        const float a1 = angle - trail * twoPi * static_cast<float> (i) / 8.0f;
        juce::Path wedge;
        wedge.addPieSegment (disc, std::min (a0, a1), std::max (a0, a1), 0.0f);
        g.setColour (theme.accent.withAlpha (0.18f * (1.0f - static_cast<float> (i) / 8.0f)));
        g.fillPath (wedge);
    }

    g.setColour (theme.accent);
    g.drawLine (c.x, c.y, c.x + r * std::sin (angle), c.y - r * std::cos (angle), 1.8f);

    // Centre marker: a ring with a dot
    g.setColour (theme.background);
    g.fillEllipse (juce::Rectangle<float> (sweepMarkerSize * 2.0f, sweepMarkerSize * 2.0f).withCentre (c));
    g.setColour (theme.accent);
    g.drawEllipse (juce::Rectangle<float> (sweepMarkerSize * 2.0f, sweepMarkerSize * 2.0f).withCentre (c), 1.6f);
    g.fillEllipse (juce::Rectangle<float> (5.0f, 5.0f).withCentre (c));

    g.setColour (theme.ink);
    g.setFont (juce::FontOptions (11.0f));
    juce::String label = sw.pendulum ? "PENDULUM " : "SWEEP ";
    label << sw.bars << (sw.bars == 1 ? " BAR" : " BARS");
    // Label on the rim, below the reach, so it never covers a player.
    g.drawText (label, juce::Rectangle<float> (140.0f, 14.0f).withCentre ({ c.x, c.y + r + 12.0f }),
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
            case Hit::Kind::stepDot:
            case Hit::Kind::clockRing: showClockMenu (hit.id); break;
            case Hit::Kind::sweep:
            case Hit::Kind::sweepRing: showSweepMenu (hit.id); break;
            case Hit::Kind::zone:
            case Hit::Kind::zoneRing:  showZoneMenu (hit.id); break;
            case Hit::Kind::none:      showEmptyMenu (toField (e.position)); break;
        }
        return;
    }

    dragging = hit;
    stepDragged = false;

    if (hit.kind != Hit::Kind::none && onBeforeEdit)
        onBeforeEdit();

    if (hit.kind == Hit::Kind::stepDot)
        if (const auto* k = field.findClock (hit.id))
        {
            dragStartStep = k->pattern[static_cast<std::size_t> (hit.index)];

            if (e.mods.isAltDown())
            {
                // Alt-click: probability 100 -> 75 -> 50 -> 25 -> 100
                auto st = dragStartStep;
                st.on = true;
                st.probability = st.probability <= 25 ? 100 : st.probability - 25;
                field.setClockStep (hit.id, hit.index, st);
                dragging = {};
                repaint();
            }
        }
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

        case Hit::Kind::sweep:  field.moveSweep (dragging.id, pos.x, pos.y); break;

        case Hit::Kind::sweepRing:
            if (const auto* sw = field.findSweep (dragging.id))
                field.setSweepRadius (dragging.id, static_cast<double> (toScreen (sw->x, sw->y).getDistanceFrom (e.position)) / heightPx);
            break;

        case Hit::Kind::stepDot:
        {
            // Up/down: pitch in semitones (6 px each). Shift: level.
            const float dy = static_cast<float> (e.getDistanceFromDragStartY());
            if (std::abs (dy) < 3.0f && ! stepDragged)
                return;

            stepDragged = true;
            auto st = dragStartStep;
            st.on = true;

            if (e.mods.isShiftDown())
                st.level = juce::jlimit (0.05, 1.0, dragStartStep.level - static_cast<double> (dy) / 120.0);
            else
                st.semitones = juce::jlimit (-12.0, 12.0, std::round (dragStartStep.semitones - static_cast<double> (dy) / 6.0));

            field.setClockStep (dragging.id, dragging.index, st);
            break;
        }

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
        case Hit::Kind::sweepRing:
        case Hit::Kind::zoneRing: setMouseCursor (juce::MouseCursor::UpDownLeftRightResizeCursor); break;
        case Hit::Kind::stepDot:  setMouseCursor (juce::MouseCursor::PointingHandCursor); break;
        case Hit::Kind::sweep:
        case Hit::Kind::none:     setMouseCursor (juce::MouseCursor::NormalCursor); break;
        case Hit::Kind::player:
        case Hit::Kind::clock:
        case Hit::Kind::zone:     setMouseCursor (juce::MouseCursor::DraggingHandCursor); break;
    }
}

void FieldView::mouseUp (const juce::MouseEvent& e)
{
    // A click on a step (no drag) switches it on or off.
    if (dragging.kind == Hit::Kind::stepDot && ! stepDragged)
    {
        auto st = dragStartStep;
        st.on = ! st.on;
        field.setClockStep (dragging.id, dragging.index, st);
    }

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
        if (onBeforeEdit) onBeforeEdit();
        const auto pos = toField (e.position);
        field.addClock (pos.x, pos.y, 8);
        repaint();
    }
}

void FieldView::mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& wheel)
{
    const auto hit = hitAt (e.position);
    const double delta = static_cast<double> (wheel.deltaY) * 0.08;

    if (hit.kind != Hit::Kind::none && onBeforeContinuousEdit)
        onBeforeContinuousEdit();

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
    else if (hit.kind == Hit::Kind::sweep || hit.kind == Hit::Kind::sweepRing)
    {
        if (const auto* sw = field.findSweep (hit.id))
            field.setSweepRadius (hit.id, sw->radius + delta);
    }

    repaint();
}

bool FieldView::isInterestedInDragSource (const SourceDetails& details)
{
    return details.description.toString().startsWith ("pool:");
}

void FieldView::itemDropped (const SourceDetails& details)
{
    if (onBeforeEdit) onBeforeEdit();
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

    juce::PopupMenu rings;
    for (int d : divisions)
        rings.addItem (addStepRingBase + d, divisionLabel (d) + ", 16 steps");

    juce::PopupMenu menu;
    menu.addSubMenu ("Add clock", clocks);
    menu.addSubMenu ("Add step ring", rings);
    menu.addItem (addSweepItem, "Add radar sweep");
    menu.addSeparator();
    menu.addSubMenu ("Add effect zone", zones);

    juce::Component::SafePointer<FieldView> safe (this);
    menu.showMenuAsync (juce::PopupMenu::Options(), [safe, at] (int result)
    {
        if (safe == nullptr || result == 0)
            return;

        if (safe->onBeforeEdit) safe->onBeforeEdit();

        if (result >= addClockBase && result <= addClockBase + 32)
            safe->field.addClock (at.x, at.y, result - addClockBase);
        else if (result >= addZoneBase && result < addZoneBase + f13ld::fxCount)
            safe->field.addZone (at.x, at.y, static_cast<f13ld::FxType> (result - addZoneBase));
        else if (result >= addStepRingBase && result <= addStepRingBase + 32)
            safe->field.addStepRing (at.x, at.y, result - addStepRingBase, 16);
        else if (result == addSweepItem)
            safe->field.addSweep (at.x, at.y);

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

    const bool euclidActive = ! k->stepMode;
    juce::PopupMenu euclid;
    euclid.addItem (euclidOff, "Every step", true, euclidActive && k->steps <= 1);
    euclid.addItem (euclid38, "E(3,8)", true, euclidActive && k->steps == 8 && k->hits == 3);
    euclid.addItem (euclid516, "E(5,16)", true, euclidActive && k->steps == 16 && k->hits == 5);
    euclid.addItem (euclid716, "E(7,16)", true, euclidActive && k->steps == 16 && k->hits == 7);
    euclid.addItem (euclid1116, "E(11,16)", true, euclidActive && k->steps == 16 && k->hits == 11);
    euclid.addSeparator();
    for (int n : { 8, 16, 32 })
        euclid.addItem (stepModeBase + n, "Step ring, " + juce::String (n) + " steps", true, k->stepMode && k->stepCount == n);
    if (k->stepMode)
    {
        euclid.addSeparator();
        euclid.addItem (-1, "Click a step: on / off", false);
        euclid.addItem (-2, "Drag up / down: pitch", false);
        euclid.addItem (-3, "Shift-drag: level", false);
        euclid.addItem (-4, "Alt-click: probability", false);
    }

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

        if (safe->onBeforeEdit) safe->onBeforeEdit();

        auto& f = safe->field;

        // Picking a Euclidean pattern leaves step-ring mode.
        if (r >= euclidOff && r <= euclid1116)
            if (const auto* clock = f.findClock (id); clock != nullptr && clock->stepMode)
                f.setClockStepMode (id, false, clock->stepCount);

        if (r == removeItem)                                    f.removeClock (id);
        else if (r >= stepModeBase && r <= stepModeBase + 32)
        {
            if (const auto* clock = f.findClock (id); clock != nullptr && ! clock->stepMode)
            {
                // Start from the clock's current rhythm: every step on, as it was playing.
                for (int i = 0; i < f13ld::Clock::maxSteps; ++i)
                {
                    auto st = clock->pattern[static_cast<std::size_t> (i)];
                    st.on = clock->steps <= 1 || f13ld::euclidHit (i, clock->steps, clock->hits, clock->rotation);
                    f.setClockStep (id, i, st);
                }
            }
            f.setClockStepMode (id, true, r - stepModeBase);
        }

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

void FieldView::showSweepMenu (int id)
{
    const auto* sw = field.findSweep (id);
    if (sw == nullptr)
        return;

    juce::PopupMenu bars;
    for (int b : { 1, 2, 3, 4, 8 })
        bars.addItem (sweepBarsBase + b, juce::String (b) + (b == 1 ? " bar" : " bars"), true, sw->bars == b);

    juce::PopupMenu motion;
    motion.addItem (sweepTurn, "Turn", true, ! sw->pendulum);
    motion.addItem (sweepPendulum, "Pendulum", true, sw->pendulum);
    motion.addSeparator();
    motion.addItem (sweepClockwise, "Clockwise", true, sw->clockwise);
    motion.addItem (sweepCounter, "Counter-clockwise", true, ! sw->clockwise);

    juce::PopupMenu gate;
    gate.addItem (sweepGateShort, "Short (1/16)", true, sw->gateBeats <= 0.26);
    gate.addItem (sweepGateMedium, "Medium (1/4)", true, sw->gateBeats > 0.26 && sw->gateBeats <= 1.01);
    gate.addItem (sweepGateLong, "Long (1 bar)", true, sw->gateBeats > 1.01);

    juce::PopupMenu menu;
    menu.addSubMenu ("One turn", bars);
    menu.addSubMenu ("Motion", motion);
    menu.addSubMenu ("Note length", gate);
    menu.addSeparator();
    menu.addItem (removeItem, "Remove sweep");

    juce::Component::SafePointer<FieldView> safe (this);
    menu.showMenuAsync (juce::PopupMenu::Options(), [safe, id] (int r)
    {
        if (safe == nullptr || r == 0)
            return;

        if (safe->onBeforeEdit) safe->onBeforeEdit();

        auto& f = safe->field;
        const auto* cur = f.findSweep (id);
        if (cur == nullptr)
            return;

        int b = cur->bars;
        bool pendulum = cur->pendulum, clockwise = cur->clockwise;
        double gateBeats = cur->gateBeats;

        if (r == removeItem) { f.removeSweep (id); safe->repaint(); return; }
        if (r >= sweepBarsBase && r <= sweepBarsBase + 16) b = r - sweepBarsBase;
        if (r == sweepTurn) pendulum = false;
        if (r == sweepPendulum) pendulum = true;
        if (r == sweepClockwise) clockwise = true;
        if (r == sweepCounter) clockwise = false;
        if (r == sweepGateShort) gateBeats = 0.25;
        if (r == sweepGateMedium) gateBeats = 1.0;
        if (r == sweepGateLong) gateBeats = 4.0;

        f.setSweepParams (id, b, pendulum, clockwise, gateBeats);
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

        if (safe->onBeforeEdit) safe->onBeforeEdit();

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

        if (safe->onBeforeEdit) safe->onBeforeEdit();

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

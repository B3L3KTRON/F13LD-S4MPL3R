#include "TapeDeck.h"

#include <cmath>

TapeDeck::TapeDeck (f13ld::Recorder& r, f13ld::StemRecorder& st) : recorder (r), stems (st)
{
    recButton.addMouseListener (this, false); // right-click on REC: master only or stems
    addAndMakeVisible (recButton);
    addAndMakeVisible (keepButton);

    recButton.setClickingTogglesState (false);
    recButton.onClick = [this] { toggleRecording(); };
    keepButton.onClick = [this] { showKeepMenu(); };

    recButton.setTooltip ("Record the output to a WAV file. Right-click: record every player as stems");
    keepButton.setTooltip ("Keep the last seconds, even if you were not recording");
    setTooltip ("Click the cassette to open the recordings folder");

    startTimerHz (30);
}

TapeDeck::~TapeDeck()
{
    stopTimer();
    if (recorder.isRecording())
        recorder.stopRecording();
    if (stems.isRecording())
    {
        if (onStemsStopping) onStemsStopping();
        stems.stop();
    }
}

void TapeDeck::setTheme (const Theme& t)
{
    theme = t;
    repaint();
}

juce::File TapeDeck::recordingsFolder()
{
    auto folder = juce::File::getSpecialLocation (juce::File::userMusicDirectory).getChildFile ("F13LD S4MPL3R");
    folder.createDirectory();
    return folder;
}

juce::File TapeDeck::newFile (const juce::String& kind)
{
    const auto stamp = juce::Time::getCurrentTime().formatted ("%Y-%m-%d %H-%M-%S");
    return recordingsFolder().getNonexistentChildFile ("F13LD " + kind + " " + stamp, ".wav", false);
}

juce::String TapeDeck::formatTime (double seconds)
{
    const int s = static_cast<int> (seconds);
    return juce::String (s / 60).paddedLeft ('0', 2) + ":" + juce::String (s % 60).paddedLeft ('0', 2);
}

void TapeDeck::showRecMenu()
{
    juce::PopupMenu menu;
    menu.addItem (1, "Record the master", ! isAnyRecording(), ! stemsMode);
    menu.addItem (2, "Record stems: every player, returns, master", ! isAnyRecording(), stemsMode);

    juce::Component::SafePointer<TapeDeck> safe (this);
    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&recButton), [safe] (int r)
    {
        if (safe == nullptr || r == 0)
            return;
        safe->stemsMode = r == 2;
        safe->repaint();
        if (safe->onMessage)
            safe->onMessage (safe->stemsMode ? "REC records stems" : "REC records the master");
    });
}

void TapeDeck::toggleRecording()
{
    if (stems.isRecording())
    {
        lastTakeSeconds = stems.recordedSeconds();
        if (onStemsStopping) onStemsStopping();
        stems.stop();

        if (onMessage)
            onMessage ("Saved " + juce::String (stems.filesWritten()) + " stems in " + stemsFolder.getFileName()
                       + "  (" + formatTime (lastTakeSeconds) + ")");
        repaint();
        return;
    }

    if (stemsMode && ! recorder.isRecording())
    {
        stemsFolder = recordingsFolder().getNonexistentChildFile (
            "F13LD stems " + juce::Time::getCurrentTime().formatted ("%Y-%m-%d %H-%M-%S"), {}, false);
        stemsFolder.createDirectory();

        if (stems.start (stemsFolder.getFullPathName().toStdString(), recorder.getSampleRate()))
        {
            lastTakeSeconds = 0.0;
            if (onStemsStarted) onStemsStarted();
            if (onMessage) onMessage ("Recording stems to " + stemsFolder.getFileName());
        }
        repaint();
        return;
    }

    if (recorder.isRecording())
    {
        const juce::File file (recorder.currentPath());
        lastTakeSeconds = recorder.recordedSeconds();
        recorder.stopRecording();

        if (onMessage)
            onMessage ("Saved " + file.getFileName() + "  (" + formatTime (lastTakeSeconds) + ")");
    }
    else
    {
        const auto file = newFile ("rec");

        if (recorder.startRecording (file.getFullPathName().toStdString()))
        {
            lastTakeSeconds = 0.0;
            if (onMessage)
                onMessage ("Recording to " + file.getFileName());
        }
        else if (onMessage)
        {
            onMessage ("Could not create " + file.getFullPathName());
        }
    }

    repaint();
}

void TapeDeck::showKeepMenu()
{
    const double available = recorder.retroAvailableSeconds();

    juce::PopupMenu menu;
    menu.addSectionHeader ("Keep the last ...");
    menu.addItem (30, "30 seconds", available >= 1.0);
    menu.addItem (60, "1 minute", available >= 31.0);
    menu.addItem (180, "3 minutes", available >= 61.0);

    juce::Component::SafePointer<TapeDeck> safe (this);
    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&keepButton), [safe] (int seconds)
    {
        if (safe != nullptr && seconds > 0)
            safe->keepLast (seconds);
    });
}

void TapeDeck::keepLast (double seconds)
{
    const auto file = newFile ("keep");
    const double length = juce::jmin (seconds, recorder.retroAvailableSeconds());
    const bool ok = length >= 1.0 && recorder.saveRetro (file.getFullPathName().toStdString(), length);

    if (onMessage)
        onMessage (ok ? "Kept " + formatTime (length) + " in " + file.getFileName() : juce::String ("Nothing to keep yet"));
}

void TapeDeck::timerCallback()
{
    if (isAnyRecording())
    {
        reelAngle += 0.12f;
        ++blink;
        repaint();
    }
}

void TapeDeck::resized()
{
    auto r = getLocalBounds();
    keepButton.setBounds (r.removeFromRight (58).withSizeKeepingCentre (58, 32));
    r.removeFromRight (6);
    recButton.setBounds (r.removeFromRight (52).withSizeKeepingCentre (52, 32));
    r.removeFromRight (10);
    cassetteArea = r.toFloat();
}

void TapeDeck::mouseUp (const juce::MouseEvent& e)
{
    if (e.eventComponent == &recButton)
    {
        if (e.mods.isPopupMenu())
            showRecMenu();
        return;
    }

    if (cassetteArea.contains (e.position))
        recordingsFolder().revealToUser();
}

void TapeDeck::paint (juce::Graphics& g)
{
    const bool rec = isAnyRecording();
    recButton.setButtonText (stemsMode ? "STEMS" : "REC");
    recButton.setColour (juce::TextButton::buttonColourId, rec ? theme.accent : theme.background);
    recButton.setColour (juce::TextButton::textColourOffId, rec ? theme.background : theme.ink);

    // Keep the cassette at a real cassette's proportions (about 1.56 : 1).
    auto r = cassetteArea;
    const float h = juce::jmin (r.getHeight(), r.getWidth() / 1.56f);
    drawCassette (g, r.withSizeKeepingCentre (h * 1.56f, h).withX (r.getX()));
}

void TapeDeck::drawCassette (juce::Graphics& g, juce::Rectangle<float> body)
{
    const bool rec = isAnyRecording();
    const float line = 1.1f;

    // Shell
    g.setColour (theme.ink);
    g.drawRoundedRectangle (body.reduced (0.5f), 3.0f, line);

    // Label strip with the counter
    auto label = body.reduced (body.getWidth() * 0.08f, body.getHeight() * 0.12f);
    auto strip = label.removeFromTop (label.getHeight() * 0.36f);
    g.setColour (theme.quiet);
    g.drawLine (strip.getX(), strip.getBottom(), strip.getRight(), strip.getBottom(), 0.8f);

    const double seconds = rec ? (stems.isRecording() ? stems.recordedSeconds() : recorder.recordedSeconds()) : lastTakeSeconds;
    g.setFont (juce::FontOptions (juce::jmax (8.0f, strip.getHeight() * 0.78f)));
    g.setColour (theme.ink);
    g.drawText (formatTime (seconds), strip, juce::Justification::centred);

    if (rec && (blink / 15) % 2 == 0)
    {
        g.setColour (theme.accent);
        const float d = strip.getHeight() * 0.42f;
        g.fillEllipse (juce::Rectangle<float> (d, d).withCentre ({ strip.getX() + d, strip.getCentreY() }));
    }

    // Tape window with two reels
    auto window = label.reduced (label.getWidth() * 0.06f, label.getHeight() * 0.12f);
    g.setColour (theme.quiet);
    g.drawRoundedRectangle (window, window.getHeight() * 0.5f, 0.8f);

    const float progress = static_cast<float> (std::fmod (seconds, tapeLengthSeconds) / tapeLengthSeconds);
    const float hub = window.getHeight() * 0.16f;
    const float maxPack = window.getHeight() * 0.44f;
    const float leftPack = hub + (maxPack - hub) * (1.0f - progress);
    const float rightPack = hub + (maxPack - hub) * progress;

    const juce::Point<float> left (window.getX() + window.getWidth() * 0.27f, window.getCentreY());
    const juce::Point<float> right (window.getX() + window.getWidth() * 0.73f, window.getCentreY());

    // Tape running between the packs, along the bottom of the window
    g.setColour (theme.quiet);
    g.drawLine (left.x, left.y + leftPack, right.x, right.y + rightPack, 0.8f);

    drawReel (g, left, hub, leftPack, reelAngle);
    drawReel (g, right, hub, rightPack, reelAngle * 0.8f);

    // Two screws, as on the real thing
    g.setColour (theme.quiet);
    for (float fx : { 0.05f, 0.95f })
        g.fillEllipse (juce::Rectangle<float> (2.0f, 2.0f).withCentre ({ body.getX() + body.getWidth() * fx, body.getBottom() - body.getHeight() * 0.1f }));
}

void TapeDeck::drawReel (juce::Graphics& g, juce::Point<float> c, float hub, float pack, float angle)
{
    g.setColour (theme.ink.withAlpha (0.18f));
    g.fillEllipse (juce::Rectangle<float> (pack * 2.0f, pack * 2.0f).withCentre (c));

    g.setColour (theme.ink);
    g.drawEllipse (juce::Rectangle<float> (hub * 2.0f, hub * 2.0f).withCentre (c), 1.0f);

    for (int i = 0; i < 3; ++i)
    {
        const float a = angle + juce::MathConstants<float>::twoPi * static_cast<float> (i) / 3.0f;
        g.drawLine (c.x, c.y, c.x + hub * std::cos (a), c.y + hub * std::sin (a), 1.0f);
    }
}

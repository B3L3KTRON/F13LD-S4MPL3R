#include "MainComponent.h"
#include "LearnOverlay.h"

#include <cmath>

namespace
{
    constexpr int topBarHeight = 56;
    constexpr int bottomBarHeight = 84;
    constexpr double maxSampleSeconds = 600.0; // 10 minutes per file
}

MainComponent::MainComponent()
{
    formats.registerBasicFormats();

    addAndMakeVisible (fieldView);
    addAndMakeVisible (shelf);
    shelf.onRemove = [this] (int slot)
    {
        pushUndo();
        removeSample (slot);
    };

    for (auto* b : { &playButton, &clearButton, &randomButton, &audioButton, &saveButton, &loadButton, &midiButton, &linkButton })
        addAndMakeVisible (b);

    // MIDI: click = learn mode, right-click (or Cmd-click) = devices, clock, templates
    midiButton.setTooltip ("Click: MIDI learn. Right-click: MIDI clock, devices, mapping templates");
    midiButton.onClick = [this]
    {
        if (juce::ModifierKeys::currentModifiers.isPopupMenu() || juce::ModifierKeys::currentModifiers.isCommandDown())
            showMidiMenu();
        else
            setLearnMode (! learnMode);
    };
    midiButton.addMouseListener (this, false);
    midi.onControl = [this] (const juce::String& t, float v, bool press) { handleMidiControl (t, v, press); };
    midi.onLearned = [this] (const juce::String& t, const MidiSync::Source& src)
    {
        showMessage (src.describe() + " -> " + t);
        if (learnOverlay != nullptr)
            learnOverlay->repaint();
    };
    midi.onClockStartStop = [this] (bool start)
    {
        if (start != playing)
            playButton.triggerClick();
    };

    linkButton.setClickingTogglesState (false);
    linkButton.setEnabled (LinkSync::isAvailable());
    linkButton.setTooltip (LinkSync::isAvailable() ? "Ableton Link: share tempo and phase with other apps on the network"
                                                   : "This build has no Ableton Link");
    linkButton.onClick = [this]
    {
        link.setEnabled (! link.isEnabled());
        if (link.isEnabled())
            link.requestTempo (tempoSlider.getValue());
        showMessage (link.isEnabled() ? "Ableton Link on" : "Ableton Link off");
        updateSyncState();
    };

    saveButton.setTooltip ("Save the session (Cmd+S, Shift for Save As)");
    loadButton.setTooltip ("Open a session (Cmd+O)");
    saveButton.onClick = [this] { saveSession (juce::ModifierKeys::currentModifiers.isShiftDown()); };
    loadButton.onClick = [this] { openSessionDialog(); };

    // Every edit in the field can be undone (Cmd+Z / Cmd+Shift+Z).
    fieldView.onBeforeEdit = [this] { pushUndo(); };
    fieldView.onBeforeContinuousEdit = [this] { pushUndo (true); };

    addAndMakeVisible (snapshotBar);
    snapshotBar.onStore = [this] (int slot) { storeSnapshot (slot); };
    snapshotBar.onRecall = [this] (int slot) { recallSnapshot (slot); };
    snapshotBar.onClear = [this] (int slot) { clearSnapshot (slot); };

    randomButton.setTooltip ("A new field from your samples: clocks, players, links, tempo");
    randomButton.onClick = [this] { randomiseField(); };

    addAndMakeVisible (tapeDeck);
    tapeDeck.onMessage = [this] (const juce::String& m) { showMessage (m); };
    tapeDeck.onStemsStarted = [this] { engine.setStemSink (&stems); };
    tapeDeck.onStemsStopping = [this] { engine.setStemSink (nullptr); };

    playButton.setClickingTogglesState (true);
    playButton.onClick = [this]
    {
        playing = playButton.getToggleState();
        playButton.setButtonText (playing ? "OFF" : "ON");
        field.setPlaying (playing);
    };

    clearButton.onClick = [this]
    {
        pushUndo();
        field.clear();
        fieldView.repaint();
    };

    audioButton.onClick = [this] { showAudioSettings(); };

    for (const auto& t : allThemes())
        themeBox.addItem (t.name, themeBox.getNumItems() + 1);
    themeBox.onChange = [this] { applyTheme (themeBox.getSelectedItemIndex()); };
    addAndMakeVisible (themeBox);

    setupSlider (tempoSlider, tempoLabel, "Tempo");
    tempoSlider.setRange (60.0, 180.0, 0.1);
    tempoSlider.setTextValueSuffix (" BPM");
    tempoSlider.onValueChange = [this]
    {
        field.setTempo (tempoSlider.getValue());
        if (link.isEnabled())
            link.requestTempo (tempoSlider.getValue());
    };
    tempoSlider.setValue (120.0);

    setupSlider (loopSlider, loopLabel, "Loop max");
    loopSlider.setRange (0.05, 3.0, 0.01);
    loopSlider.setSkewFactorFromMidPoint (0.5);
    loopSlider.setTextValueSuffix (" s");
    loopSlider.onValueChange = [this] { field.setLoopMaxSeconds (loopSlider.getValue()); };
    loopSlider.setValue (1.0);

    setupSlider (volumeSlider, volumeLabel, "Volume");
    volumeSlider.setRange (-60.0, 8.0, 0.1);
    volumeSlider.setTextValueSuffix (" dB");
    volumeSlider.onValueChange = [this]
    {
        field.setMasterGain (juce::Decibels::decibelsToGain (volumeSlider.getValue(), -60.0));
    };
    volumeSlider.setValue (-3.0);

    addAndMakeVisible (statusLabel);
    statusLabel.setJustificationType (juce::Justification::centredRight);

    themeBox.setSelectedItemIndex (themeIndex, juce::sendNotificationSync);

    setSize (1320, 800);
    setAudioChannels (0, 2);
    setWantsKeyboardFocus (true);
    startTimerHz (30);

    // After the window is up: offer to restore a field if the last run crashed.
    juce::Component::SafePointer<MainComponent> safe (this);
    juce::MessageManager::callAsync ([safe]
    {
        if (safe != nullptr)
        {
            safe->grabKeyboardFocus();
            safe->offerCrashRestore();
        }
    });
}

MainComponent::~MainComponent()
{
    stopTimer();
    engine.setStemSink (nullptr);
    shutdownAudio();
}

void MainComponent::setupSlider (juce::Slider& s, juce::Label& l, const juce::String& name)
{
    s.setSliderStyle (juce::Slider::LinearHorizontal);
    s.setTextBoxStyle (juce::Slider::TextBoxRight, false, 70, 20);
    addAndMakeVisible (s);

    l.setText (name, juce::dontSendNotification);
    l.setJustificationType (juce::Justification::centredLeft);
    addAndMakeVisible (l);
}

//==============================================================================
void MainComponent::prepareToPlay (int samplesPerBlockExpected, double sampleRate)
{
    // Called with audio stopped: safe to allocate here, never in the callback.
    const auto size = static_cast<std::size_t> (juce::jmax (samplesPerBlockExpected, 64) * 2);
    scratchL.assign (size, 0.0f);
    scratchR.assign (size, 0.0f);
    engine.prepare (sampleRate, samplesPerBlockExpected);
    recorder.prepare (sampleRate);

    if (auto* device = deviceManager.getCurrentAudioDevice())
        outputLatencySeconds = (device->getOutputLatencyInSamples() + samplesPerBlockExpected) / sampleRate;
}

void MainComponent::getNextAudioBlock (const juce::AudioSourceChannelInfo& info)
{
    auto* buffer = info.buffer;
    const int channels = buffer->getNumChannels();
    const int chunkMax = static_cast<int> (scratchL.size());

    if (chunkMax == 0)
    {
        info.clearActiveBufferRegion();
        return;
    }

    // External clock for this callback: Ableton Link first, then MIDI clock in.
    double extBeat = 0.0, extBpm = 120.0;
    if (link.transportForBlock (outputLatencySeconds, extBeat, extBpm) || midi.clockInTransport (extBeat, extBpm))
        engine.setExternalTransport (extBeat, extBpm);

    // Hosts may ask for more than they announced: render in chunks.
    for (int done = 0; done < info.numSamples;)
    {
        const int n = juce::jmin (chunkMax, info.numSamples - done);
        engine.process (scratchL.data(), scratchR.data(), n);
        recorder.push (scratchL.data(), scratchR.data(), n);

        for (int ch = 0; ch < channels; ++ch)
        {
            const float* src = ch == 0 ? scratchL.data() : (ch == 1 ? scratchR.data() : nullptr);

            if (src != nullptr)
                buffer->copyFrom (ch, info.startSample + done, src, n);
            else
                buffer->clear (ch, info.startSample + done, n);
        }

        done += n;
    }

    midi.publishTransport (engine.beatPosition(), engine.currentTempo(), engine.isPlaying());
}

void MainComponent::releaseResources() {}

//==============================================================================
int MainComponent::loadIntoPool (const juce::File& file)
{
    return loadIntoPool (file, 0.0, 0.0);
}

int MainComponent::loadIntoPool (const juce::File& file, double sliceStart, double sliceEnd)
{
    std::unique_ptr<juce::AudioFormatReader> reader (formats.createReaderFor (file));

    if (reader == nullptr || reader->lengthInSamples <= 0 || reader->sampleRate <= 0.0)
        return -1;

    const bool isSlice = sliceEnd > sliceStart;
    const auto first = isSlice ? static_cast<juce::int64> (sliceStart * reader->sampleRate) : 0;
    const auto last = isSlice ? juce::jmin (reader->lengthInSamples, static_cast<juce::int64> (sliceEnd * reader->sampleRate))
                              : reader->lengthInSamples;
    const auto frames = static_cast<int> (juce::jmin<juce::int64> (last - first,
                                                                   static_cast<juce::int64> (reader->sampleRate * maxSampleSeconds)));
    if (frames <= 0)
        return -1;

    const int channels = juce::jmin (2, static_cast<int> (reader->numChannels));

    juce::AudioBuffer<float> buffer (channels, frames);
    reader->read (&buffer, 0, frames, first, true, channels > 1);

    std::vector<float> left (buffer.getReadPointer (0), buffer.getReadPointer (0) + frames);
    std::vector<float> right;
    if (channels > 1)
        right.assign (buffer.getReadPointer (1), buffer.getReadPointer (1) + frames);

    auto name = file.getFileNameWithoutExtension();
    auto data = std::make_shared<f13ld::SampleData> (*f13ld::SampleData::fromChannels (
        std::move (left), std::move (right), reader->sampleRate, name.toStdString(), file.getFullPathName().toStdString()));
    data->sliceStart = isSlice ? sliceStart : 0.0;
    data->sliceEnd = isSlice ? sliceEnd : 0.0;

    const int slot = pool.add (data);
    if (slot >= 0)
        field.setPoolSlot (slot, pool.get (slot));

    return slot;
}

void MainComponent::mouseUp (const juce::MouseEvent& e)
{
    // Right-click on the MIDI button opens its menu.
    if (e.eventComponent == &midiButton && e.mods.isPopupMenu())
        showMidiMenu();
}

bool MainComponent::isInterestedInFileDrag (const juce::StringArray& files)
{
    for (const auto& f : files)
        if (juce::File (f).hasFileExtension (SessionData::fileExtension))
            return true;

    for (const auto& f : files)
        if (formats.findFormatForFileExtension (juce::File (f).getFileExtension()) != nullptr)
            return true;

    return false;
}

std::vector<int> MainComponent::loadFiles (const juce::StringArray& paths)
{
    std::vector<int> slots;

    for (const auto& path : paths)
    {
        const juce::File file (path);

        // A dropped folder brings in every audio file inside it.
        juce::Array<juce::File> candidates;
        if (file.isDirectory())
            candidates = file.findChildFiles (juce::File::findFiles, true, formats.getWildcardForAllFormats());
        else
            candidates.add (file);

        for (const auto& f : candidates)
        {
            const int slot = loadIntoPool (f);
            if (slot >= 0)
                slots.push_back (slot);
        }
    }

    shelf.refresh();
    return slots;
}

void MainComponent::filesDropped (const juce::StringArray& files, int x, int y)
{
    for (const auto& f : files)
        if (juce::File (f).hasFileExtension (SessionData::fileExtension))
        {
            if (readSession (juce::File (f)))
                currentSessionFile = juce::File (f);
            return;
        }

    pushUndo();

    // On the shelf: park only. On the field: park and place.
    if (shelf.getBounds().contains (x, y))
    {
        const auto slots = loadFiles (files);
        showMessage (juce::String (slots.size()) + (slots.size() == 1 ? " sample" : " samples") + " on the shelf");
        return;
    }

    const auto dropPoint = fieldView.getLocalPoint (this, juce::Point<int> (x, y)).toFloat();
    placeFiles (files, fieldView.toField (dropPoint));
}

void MainComponent::openFiles (const juce::StringArray& paths)
{
    for (const auto& f : paths)
        if (juce::File (f).hasFileExtension (SessionData::fileExtension))
        {
            if (readSession (juce::File (f)))
                currentSessionFile = juce::File (f);
            return;
        }

    placeFiles (paths, { 0.5, 0.5 });
}

void MainComponent::placeFiles (const juce::StringArray& files, juce::Point<double> pos)
{
    const auto slots = loadFiles (files);
    int placed = 0;

    for (int slot : slots)
    {
        // Spread several drops in a small spiral around the drop point.
        const double angle = placed * 2.4;
        const double r = placed == 0 ? 0.0 : 0.08 + 0.012 * placed;
        field.addPlayer (pos.x + r * std::cos (angle) / field.getAspectRatio(), pos.y + r * std::sin (angle), slot);
        ++placed;
    }

    fieldView.repaint();
}

void MainComponent::removeSample (int slot)
{
    field.removePlayersUsingSample (slot);
    field.setPoolSlot (slot, nullptr);

    // Freed once the engine has applied every command up to the removal.
    pool.remove (slot, engine.postedCommands() + field.pendingCommands());
    shelf.refresh();
    fieldView.repaint();
}

//==============================================================================
void MainComponent::randomiseField()
{
    std::vector<int> slots;
    for (int i = 0; i < pool.size(); ++i)
        if (pool.get (i) != nullptr)
            slots.push_back (i);

    if (slots.empty())
    {
        showMessage ("Put some samples on the shelf first, then press RND");
        return;
    }

    pushUndo();
    const auto result = field.randomise (slots);
    tempoSlider.setValue (result.tempo, juce::dontSendNotification);
    loopSlider.setValue (result.loopMaxSeconds, juce::dontSendNotification);
    showMessage ("New field: " + juce::String (result.players) + " players, " + juce::String (result.clocks)
                 + (result.clocks == 1 ? " clock, " : " clocks, ") + juce::String (result.zones)
                 + (result.zones == 1 ? " zone, " : " zones, ") + juce::String (field.getLinks().size()) + " links"
                 + (result.sweeps > 0 ? ", a radar sweep" : "") + (result.stepRings > 0 ? ", a step ring" : ""));
    fieldView.repaint();
}

void MainComponent::showMessage (const juce::String& text)
{
    message = text;
    messageUntil = juce::Time::currentTimeMillis() + 5000;
    statusLabel.setText (message, juce::dontSendNotification);
}

void MainComponent::timerCallback()
{
    // Stem files are named after the sample each player plays.
    if (stems.isRecording())
        for (const auto& p : field.getPlayers())
            if (const auto* sample = pool.get (p.sampleSlot))
                stems.setTrackName (p.id, sample->name);

    advanceMorph();
    updateSyncState();

    if (++autosaveCountdown >= 30 * 30) // every 30 s
    {
        autosaveCountdown = 0;
        autosaveIfChanged();
    }

    field.flush();
    pool.collectGarbage (engine.processedCommands());

    if (juce::Time::currentTimeMillis() < messageUntil)
    {
        fieldView.repaint();
        return;
    }

    const float peak = engine.masterPeak();
    const auto db = juce::Decibels::gainToDecibels (peak, -96.0f);
    const auto dot = juce::String::fromUTF8 ("  \xc2\xb7  ");
    statusLabel.setText (juce::String (field.getPlayers().size()) + " players" + dot
                         + juce::String (field.getClocks().size()) + " clocks" + dot
                         + juce::String (pool.size()) + " samples" + dot + "peak "
                         + (peak > 0.0f ? juce::String (db, 1) + " dB" : juce::String ("-inf")),
                         juce::dontSendNotification);

    fieldView.repaint();
}

void MainComponent::applyTheme (int index)
{
    themeIndex = juce::jlimit (0, static_cast<int> (allThemes().size()) - 1, index);
    const auto& t = allThemes()[static_cast<std::size_t> (themeIndex)];
    fieldView.setTheme (t);
    tapeDeck.setTheme (t);
    shelf.setTheme (t);
    snapshotBar.setTheme (t);

    auto& lf = getLookAndFeel();
    lf.setColour (juce::ResizableWindow::backgroundColourId, t.background);
    lf.setColour (juce::TextButton::buttonColourId, t.background);
    lf.setColour (juce::TextButton::buttonOnColourId, t.accent);
    lf.setColour (juce::TextButton::textColourOffId, t.ink);
    lf.setColour (juce::TextButton::textColourOnId, t.background);
    lf.setColour (juce::ComboBox::backgroundColourId, t.background);
    lf.setColour (juce::ComboBox::textColourId, t.ink);
    lf.setColour (juce::ComboBox::outlineColourId, t.quiet);
    lf.setColour (juce::ComboBox::arrowColourId, t.ink);
    lf.setColour (juce::Slider::trackColourId, t.accent);
    lf.setColour (juce::Slider::thumbColourId, t.ink);
    lf.setColour (juce::Slider::backgroundColourId, t.grid);
    lf.setColour (juce::Slider::textBoxTextColourId, t.ink);
    lf.setColour (juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
    lf.setColour (juce::Label::textColourId, t.ink);
    lf.setColour (juce::PopupMenu::backgroundColourId, t.background);
    lf.setColour (juce::PopupMenu::textColourId, t.ink);
    lf.setColour (juce::PopupMenu::highlightedBackgroundColourId, t.accent);
    lf.setColour (juce::PopupMenu::highlightedTextColourId, t.background);

    sendLookAndFeelChange();
    repaint();
}

void MainComponent::showAudioSettings()
{
    auto* selector = new juce::AudioDeviceSelectorComponent (deviceManager, 0, 2, 2, 2, false, false, true, false);
    selector->setSize (520, 360);

    juce::DialogWindow::LaunchOptions options;
    options.content.setOwned (selector);
    options.dialogTitle = "Audio output";
    options.dialogBackgroundColour = allThemes()[static_cast<std::size_t> (themeIndex)].background;
    options.useNativeTitleBar = true;
    options.resizable = false;
    options.launchAsync();
}

//==============================================================================
void MainComponent::paint (juce::Graphics& g)
{
    const auto& t = allThemes()[static_cast<std::size_t> (themeIndex)];
    g.fillAll (t.background);

    // Logo: a seal mark beside the wordmark and its katakana reading.
    auto top = getLocalBounds().removeFromTop (topBarHeight).reduced (16, 10).toFloat();
    const auto seal = top.removeFromLeft (top.getHeight());
    g.setColour (t.accent);
    g.fillRect (seal);
    g.setColour (t.background);
    g.setFont (juce::FontOptions (seal.getHeight() * 0.62f, juce::Font::bold));
    g.drawText ("F", seal, juce::Justification::centred);

    top.removeFromLeft (12.0f);
    g.setColour (t.ink);
    g.setFont (juce::FontOptions (20.0f, juce::Font::bold));
    g.drawText ("F13LD S4MPL3R", top.removeFromTop (22.0f), juce::Justification::topLeft);
    g.setColour (t.quiet);
    g.setFont (juce::FontOptions (12.0f));
    g.drawText (juce::CharPointer_UTF8 ("\xe3\x83\x95\xe3\x82\xa3\xe3\x83\xbc\xe3\x83\xab\xe3\x83\x89\xe3\x83\xbb\xe3\x82\xb5\xe3\x83\xb3\xe3\x83\x97\xe3\x83\xa9\xe3\x83\xbc"),
                top, juce::Justification::topLeft);

    g.setColour (t.grid);
    g.drawHorizontalLine (topBarHeight - 1, 0.0f, static_cast<float> (getWidth()));
    g.drawHorizontalLine (getHeight() - bottomBarHeight, 0.0f, static_cast<float> (getWidth()));
}

void MainComponent::resized()
{
    auto area = getLocalBounds();

    auto top = area.removeFromTop (topBarHeight).reduced (16, 12);
    top.removeFromLeft (260); // logo
    playButton.setBounds (top.removeFromLeft (64));
    top.removeFromLeft (8);
    clearButton.setBounds (top.removeFromLeft (64));
    top.removeFromLeft (8);
    randomButton.setBounds (top.removeFromLeft (64));
    top.removeFromLeft (8);
    audioButton.setBounds (top.removeFromLeft (72));
    top.removeFromLeft (16);
    saveButton.setBounds (top.removeFromLeft (60));
    top.removeFromLeft (8);
    loadButton.setBounds (top.removeFromLeft (60));
    top.removeFromLeft (16);
    midiButton.setBounds (top.removeFromLeft (60));
    top.removeFromLeft (8);
    linkButton.setBounds (top.removeFromLeft (72));
    themeBox.setBounds (top.removeFromRight (180));
    top.removeFromRight (12);
    statusLabel.setBounds (top);

    auto bottom = area.removeFromBottom (bottomBarHeight).reduced (16, 10);
    tapeDeck.setBounds (bottom.removeFromRight (250));
    bottom.removeFromRight (20);
    snapshotBar.setBounds (bottom.removeFromRight (8 * 26).withSizeKeepingCentre (8 * 26, 40));
    bottom.removeFromRight (20);
    bottom = bottom.withSizeKeepingCentre (bottom.getWidth(), 36);
    const int column = bottom.getWidth() / 3;

    auto placeSlider = [&bottom, column] (juce::Label& l, juce::Slider& s)
    {
        auto cell = bottom.removeFromLeft (column).reduced (6, 0);
        l.setBounds (cell.removeFromLeft (62));
        s.setBounds (cell);
    };

    placeSlider (tempoLabel, tempoSlider);
    placeSlider (loopLabel, loopSlider);
    placeSlider (volumeLabel, volumeSlider);

    shelf.setBounds (area.removeFromLeft (SampleShelf::preferredWidth));
    fieldView.setBounds (area);

    if (learnOverlay != nullptr)
        learnOverlay->setBounds (getLocalBounds());
}

// Sessions, undo/redo, snapshots and autosave for MainComponent.

#include "MainComponent.h"

#include <cmath>

//==============================================================================
// Undo / redo

void MainComponent::pushUndo (bool coalesce)
{
    const auto now = juce::Time::currentTimeMillis();

    // Scroll-wheel edits arrive in bursts: one undo step per burst.
    if (coalesce && now - lastCoalescedEdit < 700)
    {
        lastCoalescedEdit = now;
        return;
    }
    lastCoalescedEdit = coalesce ? now : 0;

    auto state = field.capture();
    if (! undoStack.empty() && f13ld::FieldModel::sameField (undoStack.back(), state))
        return;

    undoStack.push_back (std::move (state));
    if (undoStack.size() > maxUndo)
        undoStack.erase (undoStack.begin());

    redoStack.clear();
}

void MainComponent::undo()
{
    const auto current = field.capture();

    // Skip steps that look like now (a click that did not change anything).
    while (! undoStack.empty() && f13ld::FieldModel::sameField (undoStack.back(), current))
        undoStack.pop_back();

    if (undoStack.empty())
    {
        showMessage ("Nothing to undo");
        return;
    }

    redoStack.push_back (current);
    field.applyState (undoStack.back());
    undoStack.pop_back();
    afterFieldChange();
    showMessage ("Undo");
}

void MainComponent::redo()
{
    if (redoStack.empty())
    {
        showMessage ("Nothing to redo");
        return;
    }

    undoStack.push_back (field.capture());
    field.applyState (redoStack.back());
    redoStack.pop_back();
    afterFieldChange();
    showMessage ("Redo");
}

void MainComponent::afterFieldChange()
{
    tempoSlider.setValue (field.getTempo(), juce::dontSendNotification);
    loopSlider.setValue (field.getLoopMaxSeconds(), juce::dontSendNotification);
    fieldView.repaint();
}

//==============================================================================
// Snapshots

void MainComponent::storeSnapshot (int slot)
{
    snapshots[static_cast<std::size_t> (slot)] = field.capture();
    snapshotBar.setStored (slot, true);
    snapshotBar.setActive (slot);
    showMessage ("Snapshot " + juce::String (slot + 1) + " stored");
}

void MainComponent::clearSnapshot (int slot)
{
    snapshots[static_cast<std::size_t> (slot)].reset();
    snapshotBar.setStored (slot, false);
    showMessage ("Snapshot " + juce::String (slot + 1) + " cleared");
}

void MainComponent::recallSnapshot (int slot)
{
    const auto& snap = snapshots[static_cast<std::size_t> (slot)];
    if (! snap)
    {
        showMessage ("Snapshot " + juce::String (slot + 1) + " is empty");
        return;
    }

    pushUndo();
    auto target = *snap;

    if (snapshotBar.mutateOnRecall)
    {
        // A little different every time: small moves, the odd step flipped.
        juce::Random r;
        for (auto& p : target.players)
        {
            p.x = juce::jlimit (0.0, 1.0, p.x + (r.nextDouble() - 0.5) * 0.06);
            p.y = juce::jlimit (0.0, 1.0, p.y + (r.nextDouble() - 0.5) * 0.06);
        }
        for (auto& k : target.clocks)
            if (k.stepMode)
                for (int i = 0; i < k.stepCount; ++i)
                    if (r.nextFloat() < 0.06f)
                        k.pattern[static_cast<std::size_t> (i)].on = ! k.pattern[static_cast<std::size_t> (i)].on;
    }

    snapshotBar.setActive (slot);

    if (snapshotBar.morphSeconds <= 0.0)
    {
        field.applyState (target);
        afterFieldChange();
        return;
    }

    // Objects that only exist in the target appear at once; the rest glides.
    morphFrom = field.capture();
    morphTo = target;
    morphStart = juce::Time::currentTimeMillis();
    morphing = true;
    advanceMorph();
}

void MainComponent::advanceMorph()
{
    if (! morphing)
        return;

    const double elapsed = static_cast<double> (juce::Time::currentTimeMillis() - morphStart) / 1000.0;
    const double t = juce::jlimit (0.0, 1.0, elapsed / juce::jmax (0.01, snapshotBar.morphSeconds));
    const double eased = t * t * (3.0 - 2.0 * t); // smoothstep

    field.applyState (f13ld::FieldModel::interpolate (morphFrom, morphTo, eased));
    snapshotBar.setMorphProgress (static_cast<float> (t));

    if (t >= 1.0)
    {
        morphing = false;
        afterFieldChange();
    }
}

//==============================================================================
// Session files

juce::File MainComponent::appDataFolder()
{
    auto folder = juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory)
                      .getChildFile ("F13LD S4MPL3R");
    folder.createDirectory();
    return folder;
}

SessionData MainComponent::buildSession() const
{
    SessionData s;
    s.field = field.capture();
    s.snapshots = snapshots;
    s.volumeDb = volumeSlider.getValue();
    s.theme = themeIndex;
    s.morphSeconds = snapshotBar.morphSeconds;
    s.mutateOnRecall = snapshotBar.mutateOnRecall;

    for (int slot = 0; slot < pool.size(); ++slot)
        if (const auto* sample = pool.get (slot))
        {
            SessionData::SampleEntry e;
            e.slot = slot;
            e.path = juce::String::fromUTF8 (sample->path.c_str());
            e.name = juce::String::fromUTF8 (sample->name.c_str());
            e.sliceStart = sample->sliceStart;
            e.sliceEnd = sample->sliceEnd;
            s.samples.push_back (e);
        }

    return s;
}

bool MainComponent::writeSession (const juce::File& file)
{
    return file.replaceWithText (buildSession().toJson());
}

bool MainComponent::applySession (const SessionData& session, const juce::File& sessionFile)
{
    // 1. Empty the field and the shelf.
    morphing = false;
    field.clear();
    for (int slot = 0; slot < pool.size(); ++slot)
        if (pool.get (slot) != nullptr)
            removeSample (slot);

    // 2. Load the samples in the background, remembering where each old slot goes.
    struct Pending
    {
        SessionData session;
        std::map<int, int> slotMap;
        juce::StringArray missing;
        int remaining = 0;
    };

    auto state = std::make_shared<Pending>();
    state->session = session;
    state->remaining = static_cast<int> (session.samples.size());
    showMessage ("Opening session: loading " + juce::String (state->remaining) + " samples...");

    if (state->remaining == 0)
    {
        finishSessionLoad (state->session, state->slotMap, state->missing);
        return true;
    }

    for (const auto& e : session.samples)
    {
        juce::File file (e.path);

        // Moved session folder: look next to the session file by name.
        if (! file.existsAsFile() && sessionFile != juce::File())
            file = sessionFile.getParentDirectory().getChildFile (juce::File (e.path).getFileName());

        auto finishOne = [this, state]
        {
            if (--state->remaining == 0)
                finishSessionLoad (state->session, state->slotMap, state->missing);
        };

        if (! file.existsAsFile())
        {
            state->missing.addIfNotAlreadyThere (juce::File (e.path).getFileName());
            finishOne();
            continue;
        }

        const int oldSlot = e.slot;
        loader.load ({ file, e.sliceStart, e.sliceEnd, false },
                     [this, state, oldSlot, finishOne, name = e.path] (std::vector<f13ld::SampleRef> samples, const juce::String&)
                     {
                         const auto slots = addToPool (samples);
                         if (! slots.empty())
                             state->slotMap[oldSlot] = slots.front();
                         else
                             state->missing.addIfNotAlreadyThere (juce::File (name).getFileName());
                         finishOne();
                     });
    }

    return true;
}

void MainComponent::finishSessionLoad (const SessionData& session, const std::map<int, int>& slotMap, const juce::StringArray& missing)
{
    // 3. Point players at the new slots; players whose sample is missing are left out.
    auto remap = [&slotMap] (f13ld::FieldModel::State st)
    {
        std::vector<f13ld::FieldModel::PlayerObject> kept;
        for (auto p : st.players)
            if (auto it = slotMap.find (p.sampleSlot); it != slotMap.end())
            {
                p.sampleSlot = it->second;
                kept.push_back (p);
            }
        st.players = std::move (kept);
        return st;
    };

    field.applyState (remap (session.field));

    for (std::size_t i = 0; i < snapshots.size(); ++i)
    {
        snapshots[i] = session.snapshots[i] ? std::optional (remap (*session.snapshots[i])) : std::nullopt;
        snapshotBar.setStored (static_cast<int> (i), snapshots[i].has_value());
    }
    snapshotBar.setActive (-1);
    snapshotBar.morphSeconds = session.morphSeconds;
    snapshotBar.mutateOnRecall = session.mutateOnRecall;

    volumeSlider.setValue (session.volumeDb, juce::sendNotificationSync);
    themeBox.setSelectedItemIndex (juce::jlimit (0, static_cast<int> (allThemes().size()) - 1, session.theme), juce::sendNotificationSync);

    undoStack.clear();
    redoStack.clear();
    afterFieldChange();

    showMessage (missing.isEmpty() ? juce::String ("Session open")
                                   : "Missing samples: " + missing.joinIntoString (", "));
}

bool MainComponent::readSession (const juce::File& file)
{
    juce::String error;
    const auto session = SessionData::fromJson (file.loadFileAsString(), error);

    if (! session)
    {
        showMessage ("Could not open " + file.getFileName() + ": " + error);
        return false;
    }

    applySession (*session, file);
    return true;
}

void MainComponent::saveSession (bool askForFile)
{
    if (! askForFile && currentSessionFile != juce::File())
    {
        if (writeSession (currentSessionFile))
            showMessage ("Saved " + currentSessionFile.getFileName());
        return;
    }

    const auto start = currentSessionFile != juce::File()
                           ? currentSessionFile
                           : juce::File::getSpecialLocation (juce::File::userMusicDirectory)
                                 .getChildFile ("F13LD S4MPL3R").getChildFile ("Untitled.f13ld");

    chooser = std::make_unique<juce::FileChooser> ("Save session", start, "*.f13ld");
    chooser->launchAsync (juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles
                              | juce::FileBrowserComponent::warnAboutOverwriting,
                          [this] (const juce::FileChooser& fc)
                          {
                              auto file = fc.getResult();
                              if (file == juce::File())
                                  return;

                              file = file.withFileExtension (SessionData::fileExtension);
                              if (writeSession (file))
                              {
                                  currentSessionFile = file;
                                  showMessage ("Saved " + file.getFileName());
                              }
                              else
                              {
                                  showMessage ("Could not save " + file.getFullPathName());
                              }
                          });
}

void MainComponent::openSessionDialog()
{
    chooser = std::make_unique<juce::FileChooser> ("Open session",
                                                   juce::File::getSpecialLocation (juce::File::userMusicDirectory)
                                                       .getChildFile ("F13LD S4MPL3R"),
                                                   "*.f13ld");
    chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                          [this] (const juce::FileChooser& fc)
                          {
                              const auto file = fc.getResult();
                              if (file.existsAsFile() && readSession (file))
                              {
                                  currentSessionFile = file;
                                  showMessage ("Opened " + file.getFileName());
                              }
                          });
}

//==============================================================================
// Autosave and crash recovery

void MainComponent::autosaveIfChanged()
{
    const auto state = field.capture();
    if (lastAutosaved && f13ld::FieldModel::sameField (*lastAutosaved, state))
        return;

    if (state.players.empty() && state.clocks.empty() && ! lastAutosaved)
        return; // nothing worth keeping yet

    writeSession (autosaveFile());
    lastAutosaved = state;
}

void MainComponent::saveOnQuit()
{
    writeSession (lastSessionFile());
    autosaveFile().deleteFile();
}

void MainComponent::offerCrashRestore()
{
    const auto file = autosaveFile();
    if (! file.existsAsFile())
        return;

    // The autosave is removed on a normal quit: finding it means the last run crashed.
    juce::Component::SafePointer<MainComponent> safe (this);
    juce::AlertWindow::showAsync (juce::MessageBoxOptions()
                                      .withIconType (juce::MessageBoxIconType::QuestionIcon)
                                      .withTitle ("Restore session?")
                                      .withMessage ("F13LD S4MPL3R did not close normally last time. Restore the field as it was?")
                                      .withButton ("Restore")
                                      .withButton ("Start empty"),
                                  [safe, file] (int result)
                                  {
                                      if (safe == nullptr)
                                          return;
                                      if (result == 1)
                                          safe->readSession (file);
                                      file.deleteFile();
                                  });
}

//==============================================================================
bool MainComponent::keyPressed (const juce::KeyPress& key)
{
    const auto mods = key.getModifiers();
    const bool cmd = mods.isCommandDown();
    const int code = key.getKeyCode();

    if (cmd && (code == 'Z' || code == 'z'))
    {
        if (mods.isShiftDown()) redo(); else undo();
        return true;
    }
    if (cmd && (code == 'S' || code == 's')) { saveSession (mods.isShiftDown()); return true; }
    if (cmd && (code == 'O' || code == 'o')) { openSessionDialog(); return true; }

    if (! cmd && code >= '1' && code <= '8')
    {
        const int slot = code - '1';
        if (mods.isShiftDown()) storeSnapshot (slot); else recallSnapshot (slot);
        return true;
    }

    if (key == juce::KeyPress::escapeKey && learnMode)
    {
        setLearnMode (false);
        return true;
    }

    if (key == juce::KeyPress::spaceKey)
    {
        playButton.triggerClick();
        return true;
    }

    return false;
}

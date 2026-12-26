#include "MidiProcessor.h"

#include <algorithm>
#include <cmath>

/*================================================================ */
// PROCESS
/*================================================================ */
void MidiProcessor::prepareToPlay(const double rate)
{
    reset();
    arp.sampleRate = static_cast<float> (rate);

    // The audio thread should not have to allocate.
    processedMidi.ensureSize(32768);
    currentInputNotesOn.reserve(512);
    currentOutputNotesOn.reserve(64);
    updatedOutputNotes.reserve(64);
}

void MidiProcessor::process(juce::MidiBuffer& midiMessages, const int numSamples, const juce::AudioPlayHead* playHead)
{
    processedMidi.clear();

    // Read once, the parameters can change during the block.
    const auto inputChannel = midiParams.inputChannel->get();
    const auto wasActivated = std::exchange(arpActivated, arpeggiatorParams.activated->get());

    // The note offs of a channel that is not listened to anymore would be missed.
    const auto channelChanged = std::exchange(lastInputChannel, inputChannel) != inputChannel;
    if (endAllNotes.exchange(false) || channelChanged) {
        releaseAll(0);
    } else if (arpActivated && !wasActivated) {
        // The arpeggiator only ends its own notes, so end the chord that is held.
        stopSoundingNotes(0);
    }

    /**
     * This will filter notes on/off and keep other messages.
     * In arpeggiator mode it will just calculate the chord notes to play
     */
    for (const auto& metadata: midiMessages) {
        const auto& m = metadata.getMessage();
        // Only notes on and off from input channel are processed, the rest is passed through.
        if (inputChannel == 0 || m.getChannel() == inputChannel) {
            if (m.isNoteOnOrOff()) {
                mapNote(m, metadata.samplePosition);
            } else {
                if (m.isAllNotesOff() || m.isAllSoundOff()) {
                    releaseAll(metadata.samplePosition);
                }
                processedMidi.addEvent(m, metadata.samplePosition);
            }
        }
    }

    /**
     * If arpeggiator is activated, we need to calculate which note will be sent at which time.
     */
    if (arpActivated) {
        processArpeggiator(numSamples, playHead);
    }

    trackSoundingNotes(processedMidi);
    displayedNote = lastNoteOn.note;
    midiMessages.swapWith(processedMidi);
}

/*================================================================ */
// CHORD MAPPING
/*================================================================ */
/*
    There are many cases to take in account here.
    We want the input to be monophonic, so we need to know which was the last played note and
    if there are some notes still on to be played when the last one is released.
*/
void MidiProcessor::mapNote(const juce::MidiMessage& m, const int samplePosition)
{
    // The output channel will be the original one or the one defined by the parameter knob.
    const auto outputChannel = midiParams.outputChannel->get();
    const auto channel = outputChannel == 0 ? m.getChannel() : outputChannel;
    const NoteState noteState {m.getNoteNumber(), channel, m.getVelocity() };
    if (m.isNoteOn()) {
        // Add the note to the vector of current notes played.
        currentInputNotesOn.push_back(noteState);

        // If the note changed, turn off the previous notes before adding the new ones. The same note can come again without
        // a note off, on another channel or with another mapping.
        if (lastNoteOn.note > -1 && (noteState.note != lastNoteOn.note || sameKeySoundsDifferent(noteState))) {
            stopCurrentNotes(noteState.velocity, samplePosition);
        }

        // Play the received note.
        playMappedNotes(noteState, samplePosition);
    } else {
        // For every note off, remove the received note from the vector of current notes held.
        removeHeldNote(noteState.note);

        // Turn off the corresponding notes for the current note off if it's the same as the last played note.
        // Otherwise, it means the released note was not active, so we don't need to do anything (case of multiple notes held)
        if (noteState.note == lastNoteOn.note) {
            stopCurrentNotes(noteState.velocity, samplePosition);

            // If there were still some notes held, play the last one.
            if (!currentInputNotesOn.empty()) {
                playMappedNotes(currentInputNotesOn.back(), samplePosition);
            } else {
                // No note is currently played.
                lastNoteOn.reset();
                if (arp.currentNote.note != -1) {
                    processedMidi.addEvent(juce::MidiMessage::noteOff(arp.currentNote.channel, arp.currentNote.note,
                                                                      noteState.velocity), samplePosition);
                }
                arp.reset();
                currentOutputNotesOn.clear();
            }
        }
    }
}

void MidiProcessor::playMappedNotes(const NoteState& noteState, const int samplePosition)
{
    // First recalculate the output notes vector.
    getMappedNotes(noteState, currentOutputNotesOn);
    playCurrentNotes(samplePosition);
    lastNoteOn = noteState;
    arp.currentIndex = 0;
}

void MidiProcessor::playCurrentNotes(const int samplePosition)
{
    // Nothing to do here if arpeggiator is on, it has its own loop to play the notes.
    if (arpActivated) {
        return;
    }

    for (const auto noteState: currentOutputNotesOn) {
        if (noteState.isPlayable()) {
            processedMidi.addEvent(juce::MidiMessage::noteOn(noteState.channel, noteState.note, noteState.velocity),
                                   samplePosition);
        }
    }
}

void MidiProcessor::stopCurrentNotes(const juce::uint8 velocity, const int samplePosition)
{
    if (arpActivated) { return; }

    for (const auto& noteState: currentOutputNotesOn) {
        if (noteState.isPlayable()) {
            processedMidi.addEvent(juce::MidiMessage::noteOff(noteState.channel, noteState.note, velocity), samplePosition);
        }
    }
}

bool MidiProcessor::sameKeySoundsDifferent(const NoteState& noteState)
{
    getMappedNotes(noteState, updatedOutputNotes);
    return !std::equal(updatedOutputNotes.begin(), updatedOutputNotes.end(), currentOutputNotesOn.begin(), currentOutputNotesOn.end(),
                       [](const auto& a, const auto& b) { return a.note == b.note && a.channel == b.channel; });
}

void MidiProcessor::removeHeldNote(const int note)
{
    std::erase_if(currentInputNotesOn,
                  [&note](const auto& note_state) {
                      return note_state.note == note;
                  });
}

void MidiProcessor::stopSoundingNotes(const int samplePosition)
{
    trackSoundingNotes(processedMidi);
    for (size_t channel = 0; channel < soundingNotes.size(); channel++) {
        for (size_t note = 0; note < soundingNotes[channel].size(); note++) {
            if (soundingNotes[channel][note]) {
                processedMidi.addEvent(juce::MidiMessage::noteOff(static_cast<int>(channel) + 1, static_cast<int>(note)),
                                       samplePosition);
            }
        }
    }
    arp.currentNote.reset();
}

void MidiProcessor::releaseAll(const int samplePosition)
{
    stopSoundingNotes(samplePosition);
    currentInputNotesOn.clear();
    currentOutputNotesOn.clear();
    lastNoteOn.reset();
    arp.reset();
}

void MidiProcessor::trackSoundingNotes(const juce::MidiBuffer& midi)
{
    for (const auto metadata: midi) {
        const auto status = metadata.data[0] & 0xf0;
        if (metadata.numBytes == 3 && (status == 0x90 || status == 0x80)) {
            soundingNotes[metadata.data[0] & 0x0f][metadata.data[1] & 0x7f] = status == 0x90 && metadata.data[2] != 0;
        }
    }
}

void MidiProcessor::getMappedNotes(const NoteState& noteState, std::vector<NoteState>& mappedNotes) const
{
    mappedNotes.clear();
    const int baseNote = noteState.note % 12;
    const auto octaveTranspose = midiParams.octaveTranspose->get();

    // If there's an octave transpose, add the root note at its original height.
    if (octaveTranspose != 0) {
        mappedNotes.push_back(noteState);
    }

    // Then add all the notes from the mapping vector at the transposed height.
    const auto mapping = notesMapping[static_cast<size_t>(baseNote)].load();
    for (int semitones = kLowestMapping; semitones <= kHighestMapping; semitones++) {
        if ((mapping >> (semitones - kLowestMapping)) & 1) {
            mappedNotes.push_back({noteState.note + semitones + octaveTranspose * 12, noteState.channel, noteState.velocity});
        }
    }
}

/*================================================================ */
// ARPEGGIATOR
/*================================================================ */
void MidiProcessor::processArpeggiator(const int numSamples, const juce::AudioPlayHead* playHead)
{
    juce::AudioPlayHead::PositionInfo positionInfo;
    if (playHead != nullptr) {
        positionInfo = playHead->getPosition().orFallback(juce::AudioPlayHead::PositionInfo {});
    }

    // Update the arpeggiated notes if there's been an update in NoteParam listener
    // and the updated mapping is the currently played note.
    if (arp.noteUpdated > -1 && lastNoteOn.note % 12 == arp.noteUpdated) {
        arp.noteUpdated = -1;
        getMappedNotes(lastNoteOn, updatedOutputNotes);
        if (updatedOutputNotes.size() < currentOutputNotesOn.size()) {
            arp.currentIndex = juce::jmin(arp.currentIndex, static_cast<int>(updatedOutputNotes.size()) - 1);
        }
        currentOutputNotesOn.swap(updatedOutputNotes);
    }

    // The synced arpeggiator is used only in a DAW context currently playing.
    // The note duration will still use the current BPM to be calculated anyway.
    if (arpeggiatorParams.synced->get() && positionInfo.getIsPlaying()
        && std::abs(positionInfo.getPpqPosition().orFallback(1e9)) < 1e9 // steps get lost in larger numbers
        && positionInfo.getBpm().orFallback(60.) > 0. && positionInfo.getBpm().orFallback(60.) < 1e5) {
        arpeggiateSync(numSamples, positionInfo);
    } else {
        arpeggiate(numSamples, positionInfo);
    }
}

int MidiProcessor::getArpeggiatorNoteDuration(const juce::AudioPlayHead::PositionInfo& positionInfo)
{
    if (arpeggiatorParams.synced->get() && positionInfo.getBpm().orFallback(0.) > 0.) {
        arp.division = Notes::divisions[static_cast<size_t>(arpeggiatorParams.syncRate->get())].division;
        auto bpm = positionInfo.getBpm().orFallback(60.);
        auto samplesPerBeat = arp.sampleRate / (bpm / 60.);
        return static_cast<int> (juce::jlimit(1., 1e9, std::ceil(samplesPerBeat * arp.division)));
    }
    return static_cast<int> (std::ceil(arp.sampleRate * .1 * (.1 + (5. - 5. * arpeggiatorParams.rate->get()))));
}

// This is a simple arpeggiator function that does not care about transport timing because it's not in a playing context.
void MidiProcessor::arpeggiate(const int numSamples, const juce::AudioPlayHead::PositionInfo& positionInfo)
{
    auto noteDuration = getArpeggiatorNoteDuration(positionInfo);
    /*
    There are two possibilities here :
    - The number of samples of the current block is less than the number of samples of the note duration.
      => There can be only one note played during the block, and it will happen when note duration is before the next block compared
         to the elapsed time since last note was played.
    - The number of samples of the current block is greater than the number of samples of the note duration.
      => We loop through the number of samples and count elapsed time until no more note can be played.
    */
    if (numSamples < noteDuration) {
        if (arp.time + numSamples >= noteDuration) {
            const auto offset = juce::jmax(0, juce::jmin(noteDuration - arp.time, numSamples - 1));
            playArpeggiatorNote(offset);
        }
        arp.time = (arp.time + numSamples) % noteDuration;
    } else {
        while (arp.time < numSamples) {
            const auto offset = arp.time + noteDuration;
            if (offset < numSamples) {
                playArpeggiatorNote(offset);
            }
            arp.time += noteDuration;
        }
        arp.time = arp.time % numSamples;
    }
}

// The synced arpeggiator is used when there's a track playing in a DAW, and it requires a few calculations to snap to the grid.
void MidiProcessor::arpeggiateSync(const int numSamples, const juce::AudioPlayHead::PositionInfo& positionInfo)
{
    auto beatPosition = positionInfo.getPpqPosition();
    auto samplesPerBeat = arp.sampleRate / (positionInfo.getBpm().orFallback(60.) / 60.);
    int offset { 0 };

    // The host jumped back, to the start of a loop for example: find the next position from there.
    if (*beatPosition < arp.lastBeatPosition) {
        arp.nextBeatKnown = false;
    }
    arp.lastBeatPosition = *beatPosition;

    while (offset < numSamples) {
        // Reset the position calculation if the division has changed.
        const auto lastDivision = Notes::divisions[static_cast<size_t>(arpeggiatorParams.syncRate->get())].division;
        if (!juce::exactlyEqual(arp.division, lastDivision)) {
            // Update the current division from parameter
            arp.division = lastDivision;
            arp.nextBeatKnown = false;
        }

        // We need to get the current quarter note and see what's the next candidate position to snap to the current time division.
        if (!arp.nextBeatKnown) {
            int nb_divisions = 0; // the song can be exactly on a step
            while (!arp.nextBeatKnown) {
                // For divisions greater than 1.0, we just snap to the next quarter note.
                const auto nextDivision = std::floor(*beatPosition) + (nb_divisions * std::min(1., arp.division));
                if (nextDivision >= *beatPosition) {
                    arp.nextBeatPosition = nextDivision;
                    arp.nextBeatKnown = true;
                }

                nb_divisions++;
            }
        }

        // The host jumped ahead: leave out what lies in between.
        if (arp.nextBeatPosition + arp.division <= *beatPosition) {
            arp.nextBeatPosition += std::ceil((*beatPosition - arp.nextBeatPosition) / arp.division) * arp.division;
        }

        // (The fraction makes up for rounding: a step exactly at the end of the block belongs to the next one.)
        // The next "snapping" time division occurs in this block! We need to calculate the offset here and play the note.
        offset = juce::jmax(0, static_cast<int> ((arp.nextBeatPosition - *beatPosition) * samplesPerBeat + 1e-3));
        if (offset < numSamples) {
            playArpeggiatorNote(offset);
            arp.nextBeatPosition += arp.division;
        }
    }
}

void MidiProcessor::playArpeggiatorNote(const int offset)
{
    if (arp.currentNote.note > -1) {
        processedMidi.addEvent(juce::MidiMessage::noteOff(arp.currentNote.channel, arp.currentNote.note), offset);
        arp.currentNote.reset();
    }

    if (!currentOutputNotesOn.empty()) {
        arp.currentNote = currentOutputNotesOn[static_cast<size_t>(arp.currentIndex)];
        if (arp.currentNote.isPlayable()) {
            processedMidi.addEvent(
                    juce::MidiMessage::noteOn(arp.currentNote.channel, arp.currentNote.note, arp.currentNote.velocity),
                    offset);
        } else {
            arp.currentNote.reset(); // a rest, chords leave such notes out as well
        }
        arp.currentIndex = (arp.currentIndex + 1) % static_cast<int>(currentOutputNotesOn.size());
    }
}

/*================================================================ */
// PARAMETERS
/*================================================================ */
void MidiProcessor::addParameters(juce::AudioProcessor& p)
{
    midiParams.addParams(p);
    arpeggiatorParams.addParams(p);
    noteParams.addParams(p);

    // Each note param has its own listener and lambda function so only the corresponding note
    // is updated in the notesMapping vector. It also avoids testing paramID in parameterChanged method.
    for (auto& noteParam: noteParams.notes) {
        noteParam->update = [this, &noteParam]() { updateNoteMapping(*noteParam); };
    }

    initParameters();
}

Params::MidiParams& MidiProcessor::getMidiParams()
{
    return midiParams;
}

void MidiProcessor::initParameters()
{
    for (auto& noteParam: noteParams.notes) {
        updateNoteMapping(*noteParam);
    }
}

// This method is called by the lambda associated to every noteParam when one of the note parameters is updated.
void MidiProcessor::updateNoteMapping(const Params::NoteParam& inNoteParam)
{
    std::uint64_t new_mapping = 0;
    const auto insert = [&new_mapping](const int semitones) {
        new_mapping |= std::uint64_t { 1 } << (semitones - kLowestMapping);
    };
    // There's a slider on each note defining a new interval to add.
    if (inNoteParam.mapNote->get()) {
        auto transpose = inNoteParam.transpose->get();
        // Add the transposed value first, it's the root note.
        insert(transpose);

        // Then add the selected intervals.
        for (const auto& interval_param : inNoteParam.intervals) {
            insert(transpose + interval_param->interval->get());
        }
    } else {
        insert(0);
    }

    // Finally, replace the old mapping.
    notesMapping[static_cast<size_t>(inNoteParam.noteIndex)] = new_mapping;

    // Notify arpeggiator that there's been an update on this note.
    arp.noteUpdated = inNoteParam.noteIndex;
}

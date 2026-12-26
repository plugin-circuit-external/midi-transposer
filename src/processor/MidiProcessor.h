#pragma once

#include <juce_audio_basics/juce_audio_basics.h>
#include <juce_audio_processors/juce_audio_processors.h>

#include <array>
#include <atomic>
#include <bitset>

#include "params/Params.h"

class MidiProcessor
{
public:
    MidiProcessor() = default;

    void prepareToPlay(double rate);
    void process(juce::MidiBuffer& midiMessages, int numSamples, const juce::AudioPlayHead* playHead);

    /** Forgets the held keys. The next block ends the notes that still sound. */
    void reset() { endAllNotes = true; }
    void addParameters(juce::AudioProcessor& p);

    [[nodiscard]] int getLastNoteOn() const { return displayedNote; }

    /** For an editor whose processor plays elsewhere. */
    void setLastNoteOn(int note) { displayedNote = note; }

    Params::MidiParams& getMidiParams();

    Params::NoteParams& getNoteParams() { return noteParams; }
    Params::ArpeggiatorParams& getArpeggiatorParams() { return arpeggiatorParams; }
private:
    // Parameters declared in helper struct. The lambda will be called when a corresponding parameter is changed.
    Params::MidiParams midiParams;
    Params::NoteParams noteParams;
    Params::ArpeggiatorParams arpeggiatorParams;

    juce::MidiBuffer processedMidi;

    // The semitones each note is mapped to, one bit each. Parameters change them while the audio thread plays.
    static constexpr int kLowestMapping = -24;
    static constexpr int kHighestMapping = 24;
    std::array<std::atomic<std::uint64_t>, 12> notesMapping {};

    struct NoteState {
        int note { -1 };
        int channel { 0 };
        juce::uint8 velocity { 0 };

        void reset() { note = -1; }
        [[nodiscard]] bool isPlayable() const { return note >= 0 && note < 128; }
    };
    NoteState lastNoteOn;
    std::atomic<int> displayedNote { -1 };
    std::vector<NoteState> currentInputNotesOn;
    std::vector<NoteState> currentOutputNotesOn;
    std::vector<NoteState> updatedOutputNotes;

    // Used to calculate the arpeggiator note positions.
    struct Arpeggiator 
    {
        float     sampleRate { 0.f };
        int       time { 0 };
        double    division { 0. };
        double    nextBeatPosition { 0. };
        bool      nextBeatKnown { false }; // 0 is a position like any other, and there are positions below it
        double    lastBeatPosition { 0. };
        int       currentIndex { 0 };
        std::atomic<int> noteUpdated { -1 };
        NoteState currentNote;

        void reset()
        {
            time             = 0;
            currentIndex     = 0;
            noteUpdated      = -1;
            division         = 0.;
            nextBeatPosition = 0.;
            nextBeatKnown    = false;
            lastBeatPosition = 0.;
            currentNote.reset();
        }
    };
    Arpeggiator arp;

    // Every note that was sent and not ended yet.
    std::array<std::bitset<128>, 16> soundingNotes;
    std::atomic<bool> endAllNotes { false };
    bool arpActivated { false };
    int lastInputChannel { -1 };
    
    // -----------------------------------
    // Process the input midi events
    void mapNote(const juce::MidiMessage& m, int samplePosition);
    void playMappedNotes(const NoteState& noteState, int samplePosition);
    void getMappedNotes(const NoteState& noteState, std::vector<NoteState>& mappedNotes) const;
    void playCurrentNotes(int samplePosition);
    void stopCurrentNotes(juce::uint8 velocity, int samplePosition);
    [[nodiscard]] bool sameKeySoundsDifferent(const NoteState& noteState);
    void removeHeldNote(int note);
    void stopSoundingNotes(int samplePosition);
    void releaseAll(int samplePosition);
    void trackSoundingNotes(const juce::MidiBuffer& midi);

    void processArpeggiator(int numSamples, const juce::AudioPlayHead* playHead);
    int  getArpeggiatorNoteDuration(const juce::AudioPlayHead::PositionInfo& positionInfo);
    void arpeggiate(int numSamples, const juce::AudioPlayHead::PositionInfo& positionInfo);
    void arpeggiateSync(int numSamples, const juce::AudioPlayHead::PositionInfo& positionInfo);
    void playArpeggiatorNote(int offset);
    // -----------------------------------

    // -----------------------------------
    // Manage mapping values
    void initParameters();
    void updateNoteMapping(const Params::NoteParam& inNoteParam);
    // -----------------------------------

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (MidiProcessor)
};

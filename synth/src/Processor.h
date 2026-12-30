// SPDX-License-Identifier: AGPL-3.0-only
#pragma once

#include "engine/Preset.h"
#include "engine/Synth.h"

#include <surr/Surr.h>

#include <map>

namespace surr
{
class Processor;

/** One setting, as the host sees it. The value lives in the engine. */
class Parameter : public juce::AudioProcessorParameterWithID
{
public:
    Parameter (Processor&, int index);

    float getValue() const override                         { return position.load (std::memory_order_relaxed); }
    void setValue (float newPosition) override;
    float getDefaultValue() const override                  { return info.toPosition (info.def); }
    juce::String getText (float at, int) const override     { return juce::String::fromUTF8 (info.text (info.fromPosition (at)).c_str()); }
    float getValueForText (const juce::String&) const override;
    int getNumSteps() const override;
    bool isDiscrete() const override                        { return info.discrete(); }
    bool isBoolean() const override                         { return info.unit == Unit::onOff; }
    juce::StringArray getAllValueStrings() const override;

    float real() const                                      { return synth.get (index); }
    /** As if somebody turned the knob: tells the host, and can be undone. */
    void setReal (float value);

    const int index;
    const ParamInfo& info;

private:
    Processor& owner;
    Synth& synth;
    std::atomic<float> position { 0 };
};

/** Makes tables for every SURR in the program, on one thread. */
struct TableThread : juce::TimeSliceThread
{
    TableThread() : TimeSliceThread ("SURR") { startThread (Priority::normal); }
    ~TableThread() override { stopThread (2000); }
};

class Processor : public juce::AudioProcessor, private juce::TimeSliceClient
{
public:
    Processor();
    ~Processor() override;

    //============================================================================== AudioProcessor
    const juce::String getName() const override             { return "SURR"; }
    bool acceptsMidi() const override                       { return true; }
    bool producesMidi() const override                      { return false; }
    double getTailLengthSeconds() const override            { return 10; }
    int getNumPrograms() override                           { return 1; }
    int getCurrentProgram() override                        { return 0; }
    void setCurrentProgram (int) override                   {}
    const juce::String getProgramName (int) override        { return "SURR"; }
    void changeProgramName (int, const juce::String&) override {}
    bool isBusesLayoutSupported (const BusesLayout&) const override;
    void prepareToPlay (double sampleRate, int maxBlock) override;
    void releaseResources() override                        {}
    void reset() override                                   { stopNotes.store (true, std::memory_order_release); }
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    void processBlockBypassed (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    bool hasEditor() const override                         { return true; }
    juce::AudioProcessorEditor* createEditor() override;
    void getStateInformation (juce::MemoryBlock&) override;
    void setStateInformation (const void*, int) override;

    //============================================================================== Presets. Message thread.
    static const std::vector<Preset>& factory();
    static juce::File userFolder();
    /** Another place for the user's own sounds. The tests use it, so that they do not touch real ones. */
    static void setUserFolder (const juce::File&);
    /** fresh: not chosen in the window, so if nothing has been done here yet there is nothing to go back to. */
    void load (const Preset&, bool fresh = false);
    /** Reads a preset file from anywhere. False if it is not one. */
    bool loadFile (const juce::File&);
    juce::Result saveUser (const juce::String& name, const juce::String& category);
    /** What is loaded, with the values as they are now. */
    Preset current() const;
    /** Has somebody changed it since it was loaded? What the host's automation does is not counted. */
    bool edited() const;
    /** Where somebody has put a setting, from 0 to 1, whatever the host's automation does with it now. */
    float getChosen (int param) const;
    /** From a host that knows it better than the state, which has what was heard. Not a step. */
    void setChosen (int param, float position);
    /** Changes the sound a little at random. */
    void rollDice();
    /** Goes up each time the user saves a sound, in any SURR. */
    static int numSaved();

    //============================================================================== Changes from the window, which can be undone. Message thread.
    /** One gesture is one step, however many settings are in it. It lasts until every beginEdit has got its endEdit. */
    void beginEdit (int param);
    void turn (int param, float position);
    void endEdit (int param);
    /** All in one. Quick ones on the same setting right after each other become one step: the mouse wheel. */
    void turnOnce (int param, float position, bool quick = false);
    /** Lets go of everything, for a window that is closed in the middle of a drag. */
    void endAllEdits();
    /** Changes many settings in one step: those that are different in the two. */
    void change (const juce::String& what, const Values& from, const Values& to);
    static constexpr int maxSteps = 50;
    /** False if there is nothing to undo, or in the middle of a gesture. */
    bool undo()                                             { return go (true); }
    bool redo()                                             { return go (false); }
    /** What undo or redo would do. Empty if there is nothing. */
    juce::String nextUndo() const;
    juce::String nextRedo() const;

    //============================================================================== For the window
    Parameter& parameter (int index)                        { return *all[size_t (index)]; }
    /** Plays a note from the screen. */
    void playKey (int note, float velocity);                // 0 lets go. Message thread
    bool isNoteOn (int note) const                          { return (notes[size_t (note >> 6)].load (std::memory_order_relaxed) >> (note & 63) & 1) != 0; }

    Synth synth;
    std::atomic<int> windowPercent { 100 };
    /** In SK_DAW, only automation moves a setting behind the user's back. Another host can have a knob of its own that does. */
    bool onlyAutomationMoves = false;

private:
    /** Which sound it is, and what has been chosen in it. */
    struct Sound
    {
        Preset original;                                    // as it was when it was loaded
        Values chosen = defaultValues();                    // by somebody, and not by automation
        bool changedBefore = false;                         // when it was saved in a song, and we cannot see how
        bool edited() const;
    };
    struct Step
    {
        /** What was heard, and what somebody had chosen. The host's automation makes them different. */
        struct Change { int param; float before, after, chosenBefore, chosenAfter; };
        juce::String what;
        std::vector<Change> changes;                        // in the order of the settings
        std::shared_ptr<const Sound> before, after;         // only if another sound was loaded
        int quickParam = -1;
        juce::uint32 at = 0;
    };

    int useTimeSlice() override;
    void handle (const juce::uint8* data, int size);
    /** A setting in a gesture: how many times, and how it was before. */
    struct Held { int times = 0; float heard = 0, chosen = 0; bool turned = false; };

    void apply (const Values&, bool tellHost);
    void markNote (int note, bool on);
    void forgetNotes()                                      { for (auto& n : notes) n = 0; }
    void renderNotes (juce::AudioBuffer<float>&, const juce::MidiBuffer&);
    void updateTables();
    void become (Sound, const Values&, const juce::String& what, bool tellHost, bool fresh);
    void settle (bool quick = false);
    void record (Step);
    bool go (bool back);
    std::atomic<bool> prepared { false };

    juce::SharedResourcePointer<TableThread> thread;
    std::array<Parameter*, P::count> all {};
    Sound sound;                                            // these are guarded by naming
    std::vector<Step> past, future;                         // the next one to undo or redo last
    std::map<int, Held> open;                               // settings in a gesture
    juce::CriticalSection naming;                           // never taken by the audio thread

    std::array<std::atomic<juce::uint64>, 2> notes {};
    /** The keys on the screen. Even is up and odd is down, so that nothing is lost however long the sound stands still. */
    struct ScreenKey { std::atomic<juce::uint32> moves { 0 }; std::atomic<float> velocity { 0 }; };
    std::array<ScreenKey, 128> keys;
    std::array<juce::uint32, 128> movesSeen {};             // by the audio thread
    std::atomic<bool> keysMoved { false };
    bool bypassed = false;
    std::atomic<bool> stopNotes { false };
    std::atomic<int> blocks { 0 };
    int blocksSeen = 0;
};
}

// SPDX-License-Identifier: AGPL-3.0-only
#include "Processor.h"

#include "SurrAssets.h"
#include "ui/Editor.h"

namespace surr
{
namespace
{
juce::String utf8 (const std::string& s) { return juce::String::fromUTF8 (s.data(), int (s.size())); }
std::string plain (const juce::String& s) { return s.toStdString(); }

constexpr auto windowKey = "window ", editedKey = "edited ";
constexpr auto firstPreset = "keys.funker";     // what a new SURR sounds like

/** A line that is in a state, but not in a preset. -1 if it is not there: older versions did not write them all. */
int numberAfter (std::string_view text, const char* key)
{
    const auto at = text.rfind (std::string ("\n") + key);
    return at == std::string_view::npos ? -1 : juce::String (std::string (text.substr (at + 1 + strlen (key), 4))).getIntValue();
}

bool differ (float a, float b) { return std::abs (a - b) > 1.0e-4f * std::max (1.0f, std::abs (b)); }
std::atomic<int> saved { 0 };
}

Parameter::Parameter (Processor& p, int i)
    : AudioProcessorParameterWithID (juce::ParameterID { params()[size_t (i)].id, 1 }, utf8 (params()[size_t (i)].name)),
      index (i), info (params()[size_t (i)]), owner (p), synth (p.synth)
{
    position = info.toPosition (info.def);
}

void Parameter::setValue (float p)
{
    if (! std::isfinite (p))
        return;
    p = juce::jlimit (0.0f, 1.0f, p);
    position.store (p, std::memory_order_relaxed);
    synth.set (index, info.fromPosition (p));
}

void Parameter::setReal (float value) { owner.turnOnce (index, info.toPosition (value)); }

float Parameter::getValueForText (const juce::String& text) const
{
    float value = real();
    info.parse (plain (text), value);
    return info.toPosition (value);
}

int Parameter::getNumSteps() const
{
    return info.discrete() ? int (info.max - info.min) + 1 : juce::AudioProcessor::getDefaultNumParameterSteps();
}

juce::StringArray Parameter::getAllValueStrings() const
{
    juce::StringArray names;
    for (const auto& c : info.choices)
        names.add (utf8 (c));
    return names;
}

//==============================================================================
Processor::Processor() : AudioProcessor (BusesProperties().withOutput ("Out", juce::AudioChannelSet::stereo()))
{
    // The groups in the table become folders in the host's list. Their order is the order of the table.
    std::unique_ptr<juce::AudioProcessorParameterGroup> group;
    for (int i = 0; i < P::count; ++i)
    {
        const auto name = utf8 (params()[size_t (i)].group);
        if (group == nullptr || group->getName() != name)
        {
            if (group != nullptr)
                addParameterGroup (std::move (group));
            group = std::make_unique<juce::AudioProcessorParameterGroup> ("g" + juce::String (i), name, " ");
        }
        auto p = std::make_unique<Parameter> (*this, i);
        all[size_t (i)] = p.get();
        group->addChild (std::move (p));
    }
    addParameterGroup (std::move (group));

    for (const auto& p : factory())
        if (p.id == firstPreset)
        {
            sound.original = p;
            sound.chosen = p.values;
            apply (p.values, false);
        }
    thread->addTimeSliceClient (this);
}

Processor::~Processor() { thread->removeTimeSliceClient (this); }

bool Processor::isBusesLayoutSupported (const BusesLayout& l) const
{
    const auto out = l.getMainOutputChannelSet();
    return l.inputBuses.isEmpty() && (out == juce::AudioChannelSet::mono() || out == juce::AudioChannelSet::stereo());
}

void Processor::prepareToPlay (double sampleRate, int)
{
    synth.prepare (sampleRate);
    prepared = true;
    setLatencySamples (synth.latency());
    forgetNotes();
    bypassed = false;
    // What was played and let go of before there was any sound is over. A key that is still down is not.
    for (size_t i = 0; i < keys.size(); ++i)
        movesSeen[i] = keys[i].moves.load() & ~1u;
    keysMoved = true;
}

int Processor::useTimeSlice()
{
    // A synth that is only made to be asked for a state never needs its tables.
    if (! prepared)
        return 100;
    synth.updateTables();
    const int now = blocks.load (std::memory_order_relaxed);
    const bool playing = now != blocksSeen;
    blocksSeen = now;
    return playing ? 8 : 40;        // ms until next time
}

void Processor::updateTables()
{
    if (prepared)
        synth.updateTables();
}

void Processor::markNote (int note, bool on)
{
    auto& word = notes[size_t (note >> 6)];
    const auto bit = juce::uint64 (1) << (note & 63);
    on ? word.fetch_or (bit, std::memory_order_relaxed) : word.fetch_and (~bit, std::memory_order_relaxed);
}

/** Reads the bytes as they are, because a juce::MidiMessage can allocate memory. */
void Processor::handle (const juce::uint8* d, int size)
{
    if (size < 2)
        return;
    const int kind = d[0] & 0xF0, a = d[1] & 0x7F, b = size > 2 ? d[2] & 0x7F : 0;
    switch (kind)
    {
        case 0x90: if (b > 0) { synth.noteOn (d[0] & 15, a, float (b) / 127); markNote (a, true); break; } [[fallthrough]];
        case 0x80: synth.noteOff (d[0] & 15, a); markNote (a, false); break;
        case 0xA0: synth.polyPressure (a, float (b) / 127); break;
        case 0xD0: synth.pressure (float (a) / 127); break;
        case 0xE0: synth.pitchBend (float ((b << 7 | a) - 8192) / 8191.0f); break;
        case 0xB0:
            if (a == 1)                     synth.modWheel (float (b) / 127);
            else if (a == 64)               synth.sustainPedal (b >= 64);
            else if (a == 121)              { synth.modWheel (0); synth.pitchBend (0); synth.pressure (0); synth.sustainPedal (false); }
            else if (a == 120 || a == 123)  { synth.allNotesOff (a == 120); forgetNotes(); }
            break;
        default: break;
    }
}

void Processor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi)
{
    bypassed = false;
    renderNotes (buffer, midi);
}

void Processor::renderNotes (juce::AudioBuffer<float>& buffer, const juce::MidiBuffer& midi)
{
    blocks.fetch_add (1, std::memory_order_relaxed);
    const int channels = buffer.getNumChannels(), n = buffer.getNumSamples();

    bool plays = false;
    double beat = 0;
    if (auto* head = getPlayHead())
        if (const auto where = head->getPosition())
        {
            if (const auto bpm = where->getBpm())
                synth.setTempo (*bpm);
            if (const auto quarters = where->getPpqPosition(); quarters && where->getIsPlaying())
            {
                plays = true;
                beat = *quarters;
            }
        }
    synth.setSong (plays, beat);

    // An export must be right, and may take its time. Playing live, another thread does this.
    if (isNonRealtime())
        synth.updateTables();

    synth.beginBlock();
    if (stopNotes.exchange (false, std::memory_order_acquire))
    {
        synth.silence();
        forgetNotes();
    }
    if (keysMoved.exchange (false, std::memory_order_acquire))
        for (bool down : { true, false })       // new notes first, so that mono sounds glide
            for (int note = 0; note < 128; ++note)
            {
                const auto& key = keys[size_t (note)];
                auto& seen = movesSeen[size_t (note)];
                const auto moves = key.moves.load (std::memory_order_acquire);
                if (moves == seen)
                    continue;
                if (down && (moves - seen > 1 || (moves & 1) != 0))
                    synth.noteOn (1, note, key.velocity.load (std::memory_order_relaxed));
                if (down)
                    continue;
                if ((moves & 1) == 0)
                    synth.noteOff (1, note);
                markNote (note, (moves & 1) != 0);
                seen = moves;
            }

    auto* left = channels > 0 ? buffer.getWritePointer (0) : nullptr;
    auto* right = channels > 1 ? buffer.getWritePointer (1) : nullptr;
    int done = 0;
    for (const auto m : midi)
    {
        const int at = juce::jlimit (done, n, m.samplePosition);
        if (at > done && left != nullptr)
            synth.render (left + done, right != nullptr ? right + done : nullptr, at - done);
        done = at;
        handle (m.data, m.numBytes);
    }
    if (done < n && left != nullptr)
        synth.render (left + done, right != nullptr ? right + done : nullptr, n - done);
    for (int c = 2; c < channels; ++c)
        buffer.clear (c, 0, n);
}

void Processor::processBlockBypassed (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    if (std::exchange (bypassed, true))
        return buffer.clear();
    // Fades out over the first block. After that everything is forgotten, so that nothing old comes when it is let in again.
    renderNotes (buffer, {});
    buffer.applyGainRamp (0, buffer.getNumSamples(), 1, 0);
    synth.silence();
    forgetNotes();
}

void Processor::playKey (int note, float velocity)
{
    if (note < 0 || note > 127)
        return;
    auto& key = keys[size_t (note)];
    const bool isDown = (key.moves.load (std::memory_order_relaxed) & 1) != 0, down = velocity > 0;
    if (down)
        key.velocity.store (std::min (velocity, 1.0f), std::memory_order_relaxed);
    if (down || isDown)
        key.moves.fetch_add (down && isDown ? 2 : 1, std::memory_order_release);
    keysMoved.store (true, std::memory_order_release);
}

//==============================================================================
const std::vector<Preset>& Processor::factory()
{
    static const auto bank = readBank ({ SurrAssets::factory_txt, size_t (SurrAssets::factory_txtSize) });
    return bank;
}

static juce::File& otherFolder() { static juce::File f; return f; }
void Processor::setUserFolder (const juce::File& f) { otherFolder() = f; }

juce::File Processor::userFolder()
{
    if (otherFolder() != juce::File())
        return otherFolder();
    return juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory).getChildFile ("SK_DAW").getChildFile ("SURR");
}

void Processor::apply (const Values& values, bool tellHost)
{
    for (auto* p : all)
    {
        if (values[size_t (p->index)] == p->real())
            continue;       // so that automation of something else is left alone
        const float position = p->info.toPosition (values[size_t (p->index)]);
        if (tellHost && position != p->getValue())
        {
            p->beginChangeGesture();
            p->setValueNotifyingHost (position);
            p->endChangeGesture();
        }
        else
            p->setValue (position);
        // Exactly what the preset says, not what is left after going by the position.
        synth.set (p->index, values[size_t (p->index)]);
    }
}

//============================================================================== What can be undone
bool Processor::Sound::edited() const
{
    for (size_t i = 0; i < chosen.size(); ++i)
        if (differ (chosen[i], original.values[i]))
            return true;
    return changedBefore;
}

bool Processor::edited() const
{
    const juce::ScopedLock lock (naming);
    return sound.edited();
}

Preset Processor::current() const
{
    Preset p;
    {
        const juce::ScopedLock lock (naming);
        p = sound.original;
    }
    for (size_t i = 0; i < p.values.size(); ++i)
        p.values[i] = synth.get (int (i));
    return p;
}

float Processor::getChosen (int param) const
{
    const juce::ScopedLock lock (naming);
    return params()[size_t (param)].toPosition (sound.chosen[size_t (param)]);
}

void Processor::setChosen (int param, float position)
{
    if (! std::isfinite (position) || std::abs (position - getChosen (param)) < 1.0e-6f)
        return;
    const juce::ScopedLock lock (naming);
    // The state of a sound of the user's own only has what was heard. If it was not changed, it is still not.
    const bool isAsSaved = sound.original.id.empty() && ! sound.edited();
    const float value = params()[size_t (param)].clamp (params()[size_t (param)].fromPosition (juce::jlimit (0.0f, 1.0f, position)));
    sound.chosen[size_t (param)] = value;
    if (isAsSaved)
        sound.original.values[size_t (param)] = value;
}

void Processor::load (const Preset& preset, bool fresh)
{
    become ({ preset, preset.values, false }, preset.values, juce::String::fromUTF8 ("switch to ") + utf8 (preset.name), true, fresh);
}

/** Another sound in place of this one. */
void Processor::become (Sound next, const Values& values, const juce::String& what, bool tellHost, bool fresh)
{
    {
        const juce::ScopedLock lock (naming);
        settle();
        Step step { what, {}, std::make_shared<const Sound> (sound), std::make_shared<const Sound> (next), -1, 0 };
        for (int i = 0; i < P::count; ++i)
            if (const float v = synth.get (i); v != values[size_t (i)])
                step.changes.push_back ({ i, v, values[size_t (i)], sound.chosen[size_t (i)], next.chosen[size_t (i)] });
        const auto& now = sound.original;
        const bool same = step.changes.empty() && now.id == next.original.id && now.name == next.original.name && sound.edited() == next.edited();
        if (same)
            return;
        const bool nothingDone = past.empty() && future.empty() && ! sound.edited();
        sound = std::move (next);
        for (auto& [param, edit] : open)
            edit = { edit.times, values[size_t (param)], sound.chosen[size_t (param)], false };
        if (! (fresh && nothingDone))
            record (std::move (step));
    }
    synth.quieten();
    apply (values, tellHost);
    updateTables();
    if (tellHost)
        updateHostDisplay (ChangeDetails().withNonParameterStateChanged (true));
}

/** Makes a step of what the gesture has done until now. naming must be held. */
void Processor::settle (bool quick)
{
    Step step;
    for (auto& [param, edit] : open)
        if (const float v = sound.chosen[size_t (param)]; edit.turned && (v != edit.chosen || v != edit.heard))
        {
            if (step.changes.empty())
                step.what = utf8 (params()[size_t (param)].name);
            step.changes.push_back ({ param, edit.heard, v, edit.chosen, v });
            edit = { edit.times, v, v, false };
        }
    if (step.changes.empty())
        return;
    const int param = step.changes.front().param;
    const auto now = juce::Time::getMillisecondCounter();
    if (quick && ! past.empty() && past.back().quickParam == param && now - past.back().at < 700)
    {
        auto& last = past.back();
        last.at = now;
        auto& turned = last.changes.front();
        turned.after = turned.chosenAfter = step.changes.front().after;
        if (turned.after == turned.before && turned.chosenAfter == turned.chosenBefore)
            past.pop_back();
        future.clear();
        return;
    }
    if (quick)
    {
        step.quickParam = param;
        step.at = now;
    }
    record (std::move (step));
}

void Processor::record (Step step)
{
    future.clear();
    past.push_back (std::move (step));
    if (past.size() <= size_t (maxSteps))
        return;
    // Make room. Two sounds that were only listened to on the way become one step, so that a sound somebody has
    // worked on is not lost by looking through the list. Otherwise the oldest step has to go.
    for (size_t i = 0; i + 1 < past.size(); ++i)
    {
        auto& a = past[i];
        auto& b = past[i + 1];
        if (a.after == nullptr || b.before == nullptr || b.before->edited())
            continue;
        std::map<int, Step::Change> both;
        for (const auto& c : b.changes) both[c.param] = c;
        for (const auto& c : a.changes)
            if (const auto found = both.find (c.param); found != both.end()) { found->second.before = c.before; found->second.chosenBefore = c.chosenBefore; }
            else                                                             both[c.param] = c;
        b.changes.clear();
        for (const auto& [param, c] : both)
            if (c.before != c.after || c.chosenBefore != c.chosenAfter)
                b.changes.push_back (c);
        b.before = a.before;
        past.erase (past.begin() + std::ptrdiff_t (i));
        return;
    }
    past.erase (past.begin());
}

bool Processor::go (bool back)
{
    Step step;
    {
        const juce::ScopedLock lock (naming);
        auto& from = back ? past : future;
        if (from.empty() || ! open.empty())
            return false;
        step = std::move (from.back());
        from.pop_back();
        step.quickParam = -1;
        if (const auto& other = back ? step.before : step.after; other != nullptr)
            sound = *other;
        else
            for (const auto& c : step.changes)
                sound.chosen[size_t (c.param)] = back ? c.chosenBefore : c.chosenAfter;
        (back ? future : past).push_back (step);
        if (! past.empty())
            past.back().quickParam = -1;
    }
    auto values = current().values;
    for (const auto& c : step.changes)
        values[size_t (c.param)] = back ? c.before : c.after;
    if (step.before != nullptr)
        synth.quieten();
    apply (values, true);
    updateTables();
    if (step.before != nullptr)
        updateHostDisplay (ChangeDetails().withNonParameterStateChanged (true));
    return true;
}

juce::String Processor::nextUndo() const
{
    const juce::ScopedLock lock (naming);
    return past.empty() ? juce::String() : past.back().what;
}

juce::String Processor::nextRedo() const
{
    const juce::ScopedLock lock (naming);
    return future.empty() ? juce::String() : future.back().what;
}

void Processor::beginEdit (int param)
{
    {
        const juce::ScopedLock lock (naming);
        auto& edit = open.try_emplace (param, Held { 0, synth.get (param), sound.chosen[size_t (param)], false }).first->second;
        if (++edit.times > 1)
            return;
    }
    parameter (param).beginChangeGesture();
}

void Processor::turn (int param, float position)
{
    auto& p = parameter (param);
    position = juce::jlimit (0.0f, 1.0f, position);
    const bool moves = position != p.getValue();
    if (moves)
        p.setValueNotifyingHost (position);
    const juce::ScopedLock lock (naming);
    // Not what the engine has now, because automation can have been there already.
    if (auto& chosen = sound.chosen[size_t (param)]; moves || p.info.toPosition (chosen) != position)
        chosen = p.info.clamp (p.info.fromPosition (position));
    if (const auto edit = open.find (param); edit != open.end())
        edit->second.turned = true;
}

void Processor::endEdit (int param)
{
    {
        const juce::ScopedLock lock (naming);
        const auto edit = open.find (param);
        if (edit == open.end() || --edit->second.times > 0)
            return;
        // Other settings may still be held, and then all of it is one step.
        const bool last = std::all_of (open.begin(), open.end(), [] (const auto& e) { return e.second.times <= 0; });
        if (last)
        {
            settle();
            open.clear();
        }
    }
    parameter (param).endChangeGesture();
}

void Processor::turnOnce (int param, float position, bool quick)
{
    beginEdit (param);
    turn (param, position);
    if (quick)
    {
        const juce::ScopedLock lock (naming);
        if (open.size() == 1)
            settle (true);
    }
    endEdit (param);
}

void Processor::endAllEdits()
{
    std::vector<int> held;
    {
        const juce::ScopedLock lock (naming);
        for (const auto& [param, edit] : open)
            for (int i = 0; i < edit.times; ++i)
                held.push_back (param);
    }
    for (int param : held)
        endEdit (param);
}

void Processor::change (const juce::String& what, const Values& from, const Values& to)
{
    // Automation can have moved something since `from` was read. That is not a part of this.
    auto values = current().values;
    for (size_t i = 0; i < values.size(); ++i)
        if (to[i] != from[i])
            values[i] = to[i];

    {
        const juce::ScopedLock lock (naming);
        settle();
        Step step { what, {}, {}, {}, -1, 0 };
        for (int i = 0; i < P::count; ++i)
            if (const float v = to[size_t (i)]; v != from[size_t (i)])
                step.changes.push_back ({ i, from[size_t (i)], v, std::exchange (sound.chosen[size_t (i)], v), v });
        for (auto& [param, edit] : open)
            edit = { edit.times, values[size_t (param)], sound.chosen[size_t (param)], false };
        if (step.changes.empty())
            return;
        record (std::move (step));
    }
    apply (values, true);
    updateTables();
}

//==============================================================================
bool Processor::loadFile (const juce::File& file)
{
    if (! file.existsAsFile() || file.getSize() > juce::int64 (maxPresetSize))
        return false;
    juce::MemoryBlock data;
    Preset p;
    if (! file.loadFileAsData (data) || ! fromText ({ static_cast<const char*> (data.getData()), data.getSize() }, p))
        return false;
    if (p.name.empty())
        p.name = plain (file.getFileNameWithoutExtension().substring (0, 60));
    p.id.clear();
    load (p);
    return true;
}

juce::Result Processor::saveUser (const juce::String& name, const juce::String& category)
{
    const auto fileName = juce::File::createLegalFileName (name.trim()).trim();
    if (fileName.isEmpty() || fileName.startsWithChar ('.'))
        return juce::Result::fail (juce::String::fromUTF8 ("Enter a name for the sound"));
    const auto folder = userFolder();
    if (const auto made = folder.createDirectory(); made.failed())
        return made;
    auto p = current();
    if (onlyAutomationMoves)
    {
        const juce::ScopedLock lock (naming);
        p.values = sound.chosen;            // or a clip that begins with silence would give a sound that is silent
    }
    p.id.clear();
    p.about.clear();
    p.name = plain (name.trim().substring (0, 40));
    p.category = plain (category);
    // Written beside and moved in place, so that a full disk cannot leave half a file.
    const auto text = toText (p);
    if (! folder.getChildFile (fileName + ".surr").replaceWithData (text.data(), text.size()))
        return juce::Result::fail (juce::String::fromUTF8 ("Could not save. Is the disk full?"));
    ++saved;
    {
        const juce::ScopedLock lock (naming);
        // Whatever the file has, the user has not turned anything.
        p.values = sound.chosen;
        sound = { p, p.values, false };
    }
    updateHostDisplay (ChangeDetails().withNonParameterStateChanged (true));     // the song has another name in it now
    return juce::Result::ok();
}

int Processor::numSaved() { return saved; }

void Processor::rollDice()
{
    auto p = current();
    const auto from = p.values;
    auto& r = juce::Random::getSystemRandom();
    const auto nudge = [&] (int i, float most)
    {
        const auto& info = params()[size_t (i)];
        auto& v = p.values[size_t (i)];
        v = info.fromPosition (juce::jlimit (0.0f, 1.0f, info.toPosition (v) + most * (r.nextFloat() * 2 - 1)));
    };
    const auto maybe = [&] (float chance) { return r.nextFloat() < chance; };
    // Shape, brightness and modulation change most. Volume, tuning of what you hear, and playing style stay.
    static constexpr float ratios[] { 0.5f, 1, 2, 3, 4, 5, 7, 1.5f, 3.5f };
    for (int o = 0; o < numOps; ++o)
    {
        for (int w : { P::tilt, P::oddEven, P::comb, P::combSize, P::formant, P::formantAt, P::sharp, P::decay })
            if (maybe (0.5f))
                nudge (P::op (o, w), 0.18f);
        if (maybe (0.12f))
            p.values[size_t (P::op (o, P::stretch))] = r.nextFloat() * 0.3f;
        if (p.values[size_t (P::op (o, P::out))] < 0.05f && maybe (0.5f))
            p.values[size_t (P::op (o, P::ratio))] = ratios[r.nextInt (int (std::size (ratios)))];
        for (int to = 0; to < numOps; ++to)
        {
            auto& fm = p.values[size_t (P::fm + o * numOps + to)];
            if (fm > 0)                             nudge (P::fm + o * numOps + to, 0.22f);
            else if (o != to && maybe (0.10f))      fm = 0.15f + 0.25f * r.nextFloat();
        }
    }
    for (int i : { P::filter + P::cutoff, P::filter + P::resonance, P::filter + P::filterEnv, P::env1 + 1, P::env2 + 1, P::lfo1 + P::rate, P::lfo2 + P::rate,
                   int (P::detune), P::fx + P::chorus, P::fx + P::delay, P::fx + P::reverb, P::fx + P::drive })
        nudge (i, 0.12f);
    change ("dice", from, p.values);
}

//==============================================================================
void Processor::getStateInformation (juce::MemoryBlock& out)
{
    const auto text = toText (current()) + editedKey + (edited() ? "1\n" : "0\n") + windowKey + std::to_string (windowPercent.load()) + "\n";
    out.replaceAll (text.data(), text.size());
}

void Processor::setStateInformation (const void* data, int size)
{
    if (data == nullptr || size <= 0)
        return;
    const std::string_view text (static_cast<const char*> (data), size_t (size));
    Preset p;
    if (! fromText (text, p))
        return;
    if (const int percent = numberAfter (text, windowKey); percent >= 0)
        windowPercent = juce::jlimit (75, 200, percent);

    // Is it changed since it was loaded, the way somebody chose? States have said so since the end of 2026. Before that
    // we can only see it for the sounds we have ourselves.
    const int edited = numberAfter (text, editedKey);
    Sound next { p, p.values, false };
    for (const auto& ours : factory())
        if (ours.id == p.id)
            next.original = ours;
    if (edited == 0)
        next.chosen = next.original.values;
    else if (edited > 0)
        next.changedBefore = ! next.edited();
    become (std::move (next), p.values, juce::String::fromUTF8 ("sound from song"), false, true);
}

//============================================================================== What other programs use
std::unique_ptr<juce::AudioProcessor> createSynth()
{
    auto p = std::make_unique<Processor>();
    p->onlyAutomationMoves = true;
    return p;
}

const std::vector<PresetInfo>& factoryPresets()
{
    static const auto list = []
    {
        std::vector<PresetInfo> v;
        for (const auto& p : Processor::factory())
            v.push_back ({ utf8 (p.id), utf8 (p.name), utf8 (p.category), utf8 (p.about) });
        return v;
    }();
    return list;
}

bool loadPreset (juce::AudioProcessor& processor, const juce::String& id)
{
    auto* p = dynamic_cast<Processor*> (&processor);
    if (p == nullptr)
        return false;
    for (const auto& preset : Processor::factory())
        if (utf8 (preset.id) == id)
        {
            p->load (preset, true);
            return true;
        }
    return false;
}

float getChosen (const juce::AudioProcessor& processor, int parameterIndex)
{
    const auto* p = dynamic_cast<const Processor*> (&processor);
    return p != nullptr && juce::isPositiveAndBelow (parameterIndex, int (P::count)) ? p->getChosen (parameterIndex) : -1.0f;
}

void setChosen (juce::AudioProcessor& processor, int parameterIndex, float position)
{
    if (auto* p = dynamic_cast<Processor*> (&processor); p != nullptr && juce::isPositiveAndBelow (parameterIndex, int (P::count)))
        p->setChosen (parameterIndex, position);
}

juce::String currentPreset (const juce::AudioProcessor& processor)
{
    const auto* p = dynamic_cast<const Processor*> (&processor);
    return p == nullptr ? juce::String() : utf8 (p->current().id);
}
}

// SPDX-License-Identifier: AGPL-3.0-only
#include "WheelPlayer.h"

#include <algorithm>

WheelPlayer::~WheelPlayer()
{
    notifyListenersOfDeletion();
    delete next.exchange (nullptr);
    delete used.exchange (nullptr);
    delete current;
}

void WheelPlayer::setMoves (Moves moves)
{
    if (moves == latest)
        return;

    latest = moves;
    delete used.exchange (nullptr);
    delete next.exchange (new Moves (std::move (moves)));
}

juce::MidiMessage WheelPlayer::toMessage (song::Wheel wheel, double value)
{
    // The middle is 8192, and there is one step more below it than above.
    if (wheel == song::Wheel::bend)
        return juce::MidiMessage::pitchWheel (1, juce::jlimit (0, 16383, 8192 + juce::roundToInt (value * (value < 0.0 ? 8192.0 : 8191.0))));

    return juce::MidiMessage::controllerEvent (1, 1, juce::jlimit (0, 127, juce::roundToInt (value * 127.0)));
}

void WheelPlayer::applyToBuffer (const te::PluginRenderContext& fc)
{
    // The old one is only let go of when the message thread has taken the one before that.
    if (used.load() == nullptr)
        if (auto* newest = next.exchange (nullptr))
        {
            used = current;
            current = newest;
        }

    if (fc.bufferForMidiMessages == nullptr)
        return;

    // Plugins let go of their wheels when the engine asks for silence.
    if (fc.bufferForMidiMessages->isAllNotesOff)
        isKnown = false;

    struct Reader
    {
        const std::pair<double, float>* at = nullptr;
        const std::pair<double, float>* end = nullptr;
    };

    const auto seconds = [this] (int samples) { return samples / juce::jmax (1.0, sampleRate); };
    const auto start = fc.editTime.getStart().inSeconds(), end = start + seconds (fc.bufferNumSamples), close = 0.5 * seconds (1);
    std::array<Reader, numWheels> readers;
    std::array<bool, numWheels> isWanted {};            // at the start of this block
    std::array<float, numWheels> first {};
    bool hasSomething = false;

    for (size_t w = 0; w < numWheels; ++w)
    {
        const auto* moves = current != nullptr && ! (*current)[w].empty() ? &(*current)[w] : nullptr;

        if (moves != nullptr && fc.isPlaying)
        {
            const auto later = std::upper_bound (moves->begin(), moves->end(), start + close, [] (double t, auto& m) { return t < m.first; });
            first[w] = later != moves->begin() ? std::prev (later)->second : 0.0f;
            readers[w].at = moves->data() + (later - moves->begin());
            readers[w].end = moves->data() + moves->size();
        }

        // A wheel that the song has nothing for belongs to whoever is playing.
        isWanted[w] = first[w] != sent[w] || (! isKnown && moves != nullptr && fc.isPlaying);
        hasSomething = hasSomething || isWanted[w] || (readers[w].at != readers[w].end && readers[w].at->first < end - close);
    }

    isKnown = true;

    if (! hasSomething)
        return;

    // Before the notes of the same moment, so that a note begins with the wheels in place
    auto& buffer = *fc.bufferForMidiMessages;
    others.swapWith (buffer);
    buffer.isAllNotesOff = others.isAllNotesOff;

    const auto send = [&] (size_t w, float value, double time)
    {
        sent[w] = value;
        buffer.addMidiMessage (toMessage ((song::Wheel) w, value), time, {});
    };

    for (size_t w = 0; w < numWheels; ++w)
        if (isWanted[w])
            send (w, first[w], 0.0);

    const auto sendUntil = [&] (double time)
    {
        for (;;)
        {
            size_t nearest = numWheels;

            for (size_t w = 0; w < numWheels; ++w)
                if (readers[w].at != readers[w].end && readers[w].at->first - start <= time && (nearest == numWheels || readers[w].at->first < readers[nearest].at->first))
                    nearest = w;

            if (nearest == numWheels)
                return;

            const auto& move = *readers[nearest].at++;

            if (move.second != sent[nearest])
                send (nearest, move.second, juce::jmax (0.0, move.first - start));
        }
    };

    for (auto& message : others)
    {
        sendUntil (juce::jmin (message.getTimeStamp() + close, end - start - close));
        buffer.add (message);
    }

    sendUntil (end - start - close);
    others.clear();
}

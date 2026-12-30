// SPDX-License-Identifier: AGPL-3.0-only
#include "WheelPlayer.h"

#include <algorithm>

WheelPlayer::~WheelPlayer()
{
    notifyListenersOfDeletion();
    delete next.exchange (nullptr);
    deleteAll (used.exchange (nullptr));
    delete current;
}

void WheelPlayer::deleteAll (Parcel* pile)
{
    while (pile != nullptr)
        delete std::exchange (pile, pile->below);
}

void WheelPlayer::setMoves (Moves moves)
{
    if (moves == latest)
        return;

    latest = moves;
    delete next.exchange (new Parcel { std::move (moves) });
    deleteAll (used.exchange (nullptr));
}

juce::MidiMessage WheelPlayer::toMessage (song::Wheel wheel, double value, int midiChannel)
{
    // The middle is 8192, and there is one step more below it than above.
    if (wheel == song::Wheel::bend)
        return juce::MidiMessage::pitchWheel (midiChannel, juce::jlimit (0, 16383, 8192 + juce::roundToInt (value * (value < 0.0 ? 8192.0 : 8191.0))));

    return juce::MidiMessage::controllerEvent (midiChannel, 1, juce::jlimit (0, 127, juce::roundToInt (value * 127.0)));
}

std::optional<std::pair<song::Wheel, double>> WheelPlayer::fromMessage (const juce::MidiMessage& m)
{
    if (m.isPitchWheel())
    {
        const auto position = m.getPitchWheelValue() - 8192;
        return std::pair { song::Wheel::bend, position / (position < 0 ? 8192.0 : 8191.0) };
    }

    if (m.isControllerOfType (1))
        return std::pair { song::Wheel::modulation, m.getControllerValue() / 127.0 };

    return {};
}

void WheelPlayer::initialise (const te::PluginInitialisationInfo&)
{
    isKnown = wasPlaying = false;
    incoming.reserve (1024);
}

void WheelPlayer::applyToBuffer (const te::PluginRenderContext& fc)
{
    // The old one goes on the pile, however many there are. The newest must never have to wait, because it can be the last.
    if (auto* newest = next.exchange (nullptr))
    {
        if (current != nullptr)
        {
            current->below = used.load();
            while (! used.compare_exchange_weak (current->below, current)) {}
        }

        current = newest;
    }

    if (fc.bufferForMidiMessages == nullptr)
        return;

    auto& buffer = *fc.bufferForMidiMessages;
    const auto seconds = [this] (int samples) { return samples / juce::jmax (1.0, sampleRate); };
    const auto start = fc.editTime.getStart().inSeconds(), end = start + seconds (fc.bufferNumSamples), close = 0.5 * seconds (1);

    // After a jump, or when a loop starts again, the song decides.
    const bool isNewPlace = fc.isPlaying && (! wasPlaying || std::abs (start - expected) > 0.001);
    wasPlaying = fc.isPlaying;
    expected = end;

    // Plugins let go of their wheels when the engine asks for silence.
    if (isNewPlace || buffer.isAllNotesOff)
        isKnown = false;

    for (size_t w = 0; w < numWheels; ++w)
    {
        auto& wheel = wheels[w];
        wheel.isInHand = wheel.isInHand && fc.isPlaying && ! isNewPlace;
        wheel.inSong = noClip;
        wheel.at = wheel.end = nullptr;

        if (fc.isPlaying && current != nullptr && ! current->moves[w].empty())
        {
            const auto& moves = current->moves[w];
            const auto later = std::upper_bound (moves.begin(), moves.end(), start + close, [] (double t, auto& m) { return t < m.first; });
            wheel.at = moves.data() + (later - moves.begin());
            wheel.end = moves.data() + moves.size();

            // The last move before this, and one that falls right between two blocks
            if (later != moves.begin())
                wheel.pass (*std::prev (later), std::prev (later)->first > start - close);
        }
    }

    // Everything goes out again in order of time, with the wheels before the notes of the same moment. What is played now
    // comes after what is in the clips, so it is sorted in. Our own memory stays here, so that it only grows once.
    incoming.clear();

    for (auto& m : buffer)
        incoming.add (m);

    const bool isAllNotesOff = buffer.isAllNotesOff;
    buffer.clear();
    buffer.isAllNotesOff = isAllNotesOff;

    for (int i = 1; i < incoming.size(); ++i)
        for (int j = i; j > 0 && incoming[j].getTimeStamp() < incoming[j - 1].getTimeStamp(); --j)
            std::swap (incoming[j], incoming[j - 1]);

    const auto send = [&] (size_t w, double time)
    {
        wheels[w].sent = wheels[w].getValue();
        buffer.addMidiMessage (toMessage ((song::Wheel) w, wheels[w].sent), time, {});
    };

    const auto sendIfNew = [&] (size_t w, double time)
    {
        if (wheels[w].getValue() != wheels[w].sent)
            send (w, time);
    };

    // The input tells at the start of each block where the wheels stand, unless they are at rest.
    for (auto& m : incoming)
        if (m.getTimeStamp() > 0.0)
            break;
        else if (const auto stands = m.getChannel() == standing ? fromMessage (m) : std::nullopt)
            wheels[(size_t) stands->first].onKeyboard = (float) stands->second;

    for (size_t w = 0; w < numWheels; ++w)
        if (! isKnown && (wheels[w].getValue() != 0.0f || wheels[w].inSong != noClip))
            send (w, 0.0);
        else
            sendIfNew (w, 0.0);

    isKnown = true;

    const auto playUntil = [&] (double time)
    {
        for (;;)
        {
            size_t nearest = numWheels;

            for (size_t w = 0; w < numWheels; ++w)
                if (const auto& wheel = wheels[w]; wheel.at != wheel.end && wheel.at->first - start <= time && (nearest == numWheels || wheel.at->first < wheels[nearest].at->first))
                    nearest = w;

            if (nearest == numWheels)
                return;

            auto& wheel = wheels[nearest];
            const auto& move = *wheel.at++;
            wheel.pass (move, true);
            sendIfNew (nearest, juce::jmax (0.0, move.first - start));
        }
    };

    for (auto& message : incoming)
    {
        const auto time = message.getTimeStamp();
        playUntil (juce::jmin (time + close, end - start - close));

        if (const auto moved = fromMessage (message))
        {
            auto& wheel = wheels[(size_t) moved->first];
            wheel.onKeyboard = (float) moved->second;

            if (message.getChannel() == turned && fc.isPlaying)
            {
                wheel.isInHand = true;
                wheel.handUntil = start + time + hold;
            }

            sendIfNew ((size_t) moved->first, time);
        }
        else
        {
            buffer.add (message);
        }
    }

    playUntil (end - start - close);

    for (size_t w = 0; w < numWheels; ++w)
        inHand[w] = wheels[w].isInHand;
}

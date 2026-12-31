// SPDX-License-Identifier: AGPL-3.0-only
#include "Stretcher.h"

#include <array>
#include <cmath>

// The library comes with Tracktion Engine, and is MIT licensed.
#if defined (__GNUC__)
 #pragma GCC diagnostic push
 #pragma GCC diagnostic ignored "-Wsign-conversion"
 #pragma GCC diagnostic ignored "-Wconversion"
 #pragma GCC diagnostic ignored "-Wshadow"
 #pragma GCC diagnostic ignored "-Wzero-as-null-pointer-constant"
 #pragma GCC diagnostic ignored "-Wunused-parameter"
 #pragma GCC diagnostic ignored "-Wfloat-conversion"
#elif defined (_MSC_VER)
 #pragma warning (push, 0)
#endif

#include <tracktion_engine/3rd_party/signalsmith-stretch/signalsmith-stretch.h>

#if defined (__GNUC__)
 #pragma GCC diagnostic pop
#elif defined (_MSC_VER)
 #pragma warning (pop)
#endif

namespace stretcher
{
using juce::int64;
using Buffer = juce::AudioBuffer<float>;

constexpr int chunk = 16384;
constexpr double highestRate = 800000.0;       // twice what anybody uses

/** Every sample in a file is somebody else's number. One that is not a number, or enormous, would spread to all that comes near it. */
void read (juce::AudioFormatReader& reader, Buffer& b, int num, int64 from)
{
    reader.read (&b, 0, num, from, true, true);

    for (int c = 0; c < b.getNumChannels(); ++c)
        for (auto *x = b.getWritePointer (c), *end = x + num; x < end; ++x)
            if (! (std::abs (*x) < 1000.0f))
                *x = 0.0f;
}

int64 getLength (int64 frames, double speed)        { return std::max ((int64) 1, (int64) std::llround ((double) frames / speed)); }

//==============================================================================
std::vector<int64> findOnsets (juce::AudioFormatReader& reader, const std::function<bool()>& shouldStop)
{
    // The level of short steps, both of the sound itself and of its changes from sample to sample. A hi-hat hardly shows in
    // the first one when there is a bass, and a kick hardly shows in the second.
    const auto step = std::max (16, juce::roundToInt (reader.sampleRate * 0.0025));
    const auto numChannels = (int) reader.numChannels;
    std::vector<std::array<float, 2>> levels;
    Buffer buffer (numChannels, step * 64);
    std::vector<float> last ((size_t) numChannels);

    for (int64 start = 0; start < reader.lengthInSamples; start += buffer.getNumSamples())
    {
        if (shouldStop != nullptr && shouldStop())
            return {};

        read (reader, buffer, buffer.getNumSamples(), start);

        for (int s = 0; s < buffer.getNumSamples() && start + s < reader.lengthInSamples; s += step)
        {
            double all = 0.0, changes = 0.0;

            for (int c = 0; c < numChannels; ++c)
                for (int i = s; i < s + step; ++i)
                {
                    const auto x = buffer.getSample (c, i), change = x - std::exchange (last[(size_t) c], x);
                    all += x * x;
                    changes += change * change;
                }

            const auto toDb = [&] (double sum) { return (float) (10.0 * std::log10 (sum / (step * numChannels) + 1.0e-9)); };
            levels.push_back ({ toDb (all), toDb (changes) });
        }
    }

    float loudest[2] = { -90.0f, -90.0f };

    for (auto& l : levels)
        for (int k : { 0, 1 })
            loudest[k] = std::max (loudest[k], l[(size_t) k]);

    // Something begins where the level rises well above what it has been for a while. A deep tone goes up and down by itself,
    // so the while is longer than half of its period.
    constexpr int before = 12, atLeastApart = 16;
    constexpr float rise = 7.0f, quietest = -45.0f;
    std::vector<int64> onsets;
    int lastFound = -atLeastApart;

    for (int i = 0; i < (int) levels.size(); ++i)
    {
        if (i - lastFound < atLeastApart)
            continue;

        for (int k : { 0, 1 })
        {
            float highest = -90.0f;

            for (int j = std::max (0, i - before); j < i; ++j)
                highest = std::max (highest, levels[(size_t) j][(size_t) k]);

            // It has to go on for more than one step, so that a single crackle is nothing.
            const auto now = i + 1 < (int) levels.size() ? std::max (levels[(size_t) i][(size_t) k], levels[(size_t) i + 1][(size_t) k]) : levels[(size_t) i][(size_t) k];

            if (now > highest + rise && levels[(size_t) i][(size_t) k] > highest + 2.0f && now > loudest[k] + quietest && now > -70.0f)
            {
                // A packed file has a little noise right before each hit. It is the last steep step that counts.
                auto at = i;

                for (int next = i + 1; next <= i + 8 && next < (int) levels.size(); ++next)
                    if (levels[(size_t) next][(size_t) k] > levels[(size_t) at][(size_t) k] + rise)
                        at = next;

                lastFound = at;
                onsets.push_back ((int64) at * step);
                break;
            }
        }
    }

    // The exact place: the first sample that is clearly above what was there. It can be at the very end of the step before.
    for (auto& onset : onsets)
    {
        const auto start = std::max ((int64) 0, onset - step);
        const auto numBefore = start < onset ? step * 2 / 3 : 0;
        Buffer around (numChannels, step * 4);
        read (reader, around, around.getNumSamples(), start);
        const auto old = numBefore > 0 ? around.getMagnitude (0, numBefore) : 0.0f, peak = around.getMagnitude (0, around.getNumSamples());

        for (int i = numBefore; i < numBefore + 3 * step; ++i)
            if (around.getMagnitude (i, 1) > old + 0.1f * (peak - old))
            {
                onset = start + i;
                break;
            }
    }

    return onsets;
}

//==============================================================================
namespace
{
/** Takes parts one after the other, and fades from each into the next. */
class Output
{
public:
    Output (juce::AudioFormatWriter& w, int channels, int fadeFrames) : writer (w), fade (fadeFrames), tail (channels, fadeFrames) {}

    /** `num` frames. A new part begins `fade` frames before the last one ends, and brings at least that many with it. */
    bool write (Buffer& b, int num, bool isNewPart)
    {
        if (isNewPart && numInTail == fade)
        {
            for (int c = 0; c < b.getNumChannels(); ++c)
            {
                b.applyGainRamp (c, 0, fade, 0.0f, 1.0f);
                b.addFromWithRamp (c, 0, tail.getReadPointer (c), fade, 1.0f, 0.0f);
            }

            numInTail = 0;
        }

        // The last frames stay here until it is known whether a new part comes.
        const auto numReady = std::max (0, numInTail + num - fade), fromTail = std::min (numInTail, numReady);

        if ((fromTail > 0 && ! writer.writeFromAudioSampleBuffer (tail, 0, fromTail))
             || (numReady > fromTail && ! writer.writeFromAudioSampleBuffer (b, 0, numReady - fromTail)))
            return false;

        for (int c = 0; c < b.getNumChannels(); ++c)
        {
            for (int i = fromTail; i < numInTail; ++i)
                tail.setSample (c, i - fromTail, tail.getSample (c, i));

            tail.copyFrom (c, numInTail - fromTail, b, c, numReady - fromTail, num - (numReady - fromTail));
        }

        numInTail += num - numReady;
        return true;
    }

    bool finish()       { return numInTail == 0 || writer.writeFromAudioSampleBuffer (tail, 0, numInTail); }

private:
    juce::AudioFormatWriter& writer;
    const int fade;
    Buffer tail;
    int numInTail = 0;
};

/** Stretches a piece of a file, and gives it out bit by bit. */
class Piece
{
public:
    Piece (juce::AudioFormatReader& r, int64 inputStart, int64 inputLength, int64 outputLength)
        : reader (r), start (inputStart), numIn (inputLength), numChannels ((int) r.numChannels)
    {
        // The window has to fit in the piece. A long one is better for tones.
        const auto speed = (double) numIn / (double) std::max ((int64) 1, outputLength);
        const auto window = std::min (reader.sampleRate * 0.12, 1.5 * (double) numIn / (1.0 + speed));

        if (window < 128.0 || outputLength < 64)
        {
            isCopied = true;
            return;
        }

        findContinuation();
        stretch.configure (numChannels, (int) window, (int) window / 4);
        numFirst = std::min ((int64) stretch.outputSeekLength ((float) speed), numIn);
        const auto first = read (0, (int) numFirst);
        stretch.outputSeek (first.getArrayOfReadPointers(), (int) numFirst);
        used = numFirst;
        rate = speed;
    }

    /** The next frames, into the buffer from `at`. */
    void take (Buffer& b, int at, int num)
    {
        if (isCopied)
        {
            const auto original = read (given, num);

            for (int c = 0; c < numChannels; ++c)
                b.copyFrom (c, at, original, c, 0, num);

            given += num;
            return;
        }

        const auto end = numFirst + std::llround ((double) (given + num) * rate);
        const auto input = read (used, (int) (end - used));
        std::vector<float*> outputs;

        for (int c = 0; c < numChannels; ++c)
            outputs.push_back (b.getWritePointer (c, at));

        stretch.process (input.getArrayOfReadPointers(), (int) (end - used), outputs.data(), num);
        used = end;
        given += num;
    }

private:
    /** The window reaches past the end of the piece, and must not find the next hit or a sudden silence there. So the piece goes
        on by repeating the last bit of it, as long as it has to be for the ends to fit together. */
    void findContinuation()
    {
        const auto toFrames = [this] (double seconds) { return (int64) (reader.sampleRate * seconds); };
        const auto longest = std::min (toFrames (0.05), numIn / 2), shortest = std::min (toFrames (0.01), longest), compared = std::min (toFrames (0.015), numIn - longest);
        const auto total = (int) (longest + compared);
        Buffer last (numChannels, total);
        stretcher::read (reader, last, total, start + numIn - total);
        double best = -2.0;
        int64 length = longest;

        // As fine at 48 kHz as at any higher rate
        const auto everyLag = std::max ((int64) 1, toFrames (1.0 / 48000.0)), everyFrame = std::max ((int64) 1, toFrames (1.0 / 16000.0));

        for (auto lag = shortest; lag <= longest; lag += everyLag)
        {
            double ab = 0.0, aa = 1.0e-9, bb = 1.0e-9;

            for (int c = 0; c < numChannels; ++c)
            {
                const auto* x = last.getReadPointer (c, total - (int) compared);

                for (int i = 0; i < (int) compared; i += (int) everyFrame)
                {
                    const double a = x[i], b = x[i - lag];
                    ab += a * b;
                    aa += a * a;
                    bb += b * b;
                }
            }

            if (const auto likeness = ab / std::sqrt (aa * bb); likeness > best + 1.0e-4)
            {
                best = likeness;
                length = lag;
            }
        }

        continuation.setSize (numChannels, (int) length);

        for (int c = 0; c < numChannels; ++c)
            continuation.copyFrom (c, 0, last, c, total - (int) length, (int) length);
    }

    Buffer read (int64 from, int num)
    {
        Buffer b (numChannels, std::max (1, num));
        b.clear();
        const auto numThere = (int) std::clamp (numIn - from, (int64) 0, (int64) num);

        if (numThere > 0)
            stretcher::read (reader, b, numThere, start + from);

        if (const auto length = continuation.getNumSamples(); length > 0)
            for (int c = 0; c < numChannels; ++c)
                for (int i = numThere; i < num; ++i)
                    b.setSample (c, i, continuation.getSample (c, (int) ((from + i - numIn) % length)));

        return b;
    }

    juce::AudioFormatReader& reader;
    const int64 start, numIn;
    const int numChannels;
    signalsmith::stretch::SignalsmithStretch<float> stretch;
    bool isCopied = false;
    int64 numFirst = 0, used = 0, given = 0;
    double rate = 1.0;
    Buffer continuation;
};
}

static std::unique_ptr<juce::AudioFormatWriter> createWriter (const juce::File& file, const juce::AudioFormatReader& like)
{
    std::unique_ptr<juce::OutputStream> stream = file.createOutputStream();

    if (stream == nullptr)
        return nullptr;

    juce::WavAudioFormat wav;
    return wav.createWriterFor (stream, juce::AudioFormatWriterOptions().withSampleRate (like.sampleRate).withNumChannels ((int) like.numChannels)
                                            .withBitsPerSample (32).withSampleFormat (juce::AudioFormatWriterOptions::SampleFormat::floatingPoint));
}

juce::Result render (juce::AudioFormatManager& formats, const juce::File& source, const juce::File& target, double speed, const std::function<bool()>& shouldStop)
{
    const auto stopped = [&] { return shouldStop != nullptr && shouldStop(); };
    std::unique_ptr<juce::AudioFormatReader> reader (formats.createReaderFor (source));

    if (reader == nullptr || reader->lengthInSamples <= 0 || reader->numChannels == 0 || ! (reader->sampleRate >= 1000.0 && reader->sampleRate <= highestRate))
        return juce::Result::fail ("cannot read the sound");

    // Before anything is written. A small file that is packed can hold many hours of silence.
    const bool isPacked = ! source.hasFileExtension ("wav;aif;aiff;flac");

    if (const auto seconds = (double) reader->lengthInSamples / reader->sampleRate; ! (speed > 0.0) || seconds / speed > maxSeconds || (isPacked && seconds > maxSeconds))
        return juce::Result::fail ("too long");

    // The ones that are not packed can be read from any place. Others can miss by a little after a jump, and a sound is
    // read in many small bits, so they are unpacked first.
    std::unique_ptr<juce::TemporaryFile> unpacked;

    if (isPacked)
    {
        unpacked = std::make_unique<juce::TemporaryFile> (target);
        auto writer = createWriter (unpacked->getFile(), *reader);
        Buffer buffer ((int) reader->numChannels, chunk);

        for (int64 at = 0; at < reader->lengthInSamples; at += chunk)
        {
            if (stopped())
                return juce::Result::fail ("stopped");

            const auto num = (int) std::min ((int64) chunk, reader->lengthInSamples - at);
            read (*reader, buffer, num, at);

            if (writer == nullptr || ! writer->writeFromAudioSampleBuffer (buffer, 0, num))
                return juce::Result::fail ("cannot write");
        }

        writer = nullptr;
        reader.reset (formats.createReaderFor (unpacked->getFile()));

        if (reader == nullptr || reader->lengthInSamples <= 0)
            return juce::Result::fail ("cannot write");
    }

    const auto numIn = reader->lengthInSamples, numOut = getLength (numIn, speed);
    const auto toFrames = [&] (double seconds) { return juce::roundToInt (reader->sampleRate * seconds); };
    const auto fade = toFrames (0.002);

    // Each part from where something begins to where the next thing does. The first one can begin with nothing in particular.
    struct Part { int64 in, out; bool isOnset; };
    std::vector<Part> parts { { 0, 0, false } };

    for (auto onset : findOnsets (*reader, shouldStop))
    {
        const auto out = std::llround ((double) onset / speed);

        if (onset < 4 * fade)
            parts[0].isOnset = true;
        else if (out - parts.back().out > 4 * fade && numOut - out > 4 * fade && numIn - onset > 4 * fade)
            parts.push_back ({ onset, out, true });
    }

    if (stopped())
        return juce::Result::fail ("stopped");

    juce::TemporaryFile temporary (target);
    auto writer = createWriter (temporary.getFile(), *reader);

    if (writer == nullptr)
        return juce::Result::fail ("cannot write");

    const auto numChannels = (int) reader->numChannels;
    Output output (*writer, numChannels, fade);
    Buffer buffer (numChannels, std::max (chunk, toFrames (0.06)));
    bool isOk = true;

    for (size_t i = 0; i < parts.size() && isOk; ++i)
    {
        const auto& part = parts[i];
        const auto in = (i + 1 < parts.size() ? parts[i + 1].in : numIn) - part.in, out = (i + 1 < parts.size() ? parts[i + 1].out : numOut) - part.out;

        // How much is copied as it is, and how much of that goes over into what is stretched
        const auto numCopied = part.isOnset ? (int) std::min ((int64) toFrames (0.05), std::min (in, out) * 2 / 5) : 0, over = numCopied / 3;
        const auto lead = i > 0 ? fade : 0;
        Piece piece (*reader, part.in + numCopied - over, in - (numCopied - over), out - (numCopied - over));
        auto left = out - numCopied;

        if (numCopied > 0)
        {
            read (*reader, buffer, lead + numCopied, part.in - lead);
            Buffer after (numChannels, over);
            piece.take (after, 0, over);

            for (int c = 0; c < numChannels; ++c)
            {
                buffer.applyGainRamp (c, lead + numCopied - over, over, 1.0f, 0.0f);
                buffer.addFromWithRamp (c, lead + numCopied - over, after.getReadPointer (c), over, 0.0f, 1.0f);
            }

            isOk = output.write (buffer, lead + numCopied, i > 0);
        }

        for (; left > 0 && isOk; left -= std::min (left, (int64) chunk))
        {
            if (stopped())
                return juce::Result::fail ("stopped");

            const auto num = (int) std::min (left, (int64) chunk);
            piece.take (buffer, 0, num);
            isOk = output.write (buffer, num, false);
        }
    }

    isOk = isOk && output.finish() && writer->flush();
    writer = nullptr;
    return isOk && temporary.overwriteTargetFileWithTemporary() ? juce::Result::ok() : juce::Result::fail ("cannot write");
}
}

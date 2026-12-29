// SPDX-License-Identifier: AGPL-3.0-only
#include "AudioRecorder.h"

namespace ui
{
/** One file. The audio thread puts sound into a queue, and a thread of its own moves it to the disk. */
struct AudioRecorder::Take : private juce::Thread
{
    Take (std::unique_ptr<juce::AudioFormatWriter> w, juce::File f, int channels, double r, double d)
        : Thread ("Recording"), writer (std::move (w)), file (std::move (f)), numChannels (channels), rate (r), delay (d),
          peaks ((size_t) peakQueue.getTotalSize()), queue ((int) (r * 8.0)), sound (channels, (int) (r * 8.0)), pieceAt ((size_t) pieceQueue.getTotalSize())
    {
        startThread (Priority::high);
    }

    ~Take() override        { finish(); }

    void finish()
    {
        signalThreadShouldExit();
        notify();
        stopThread (-1);

        if (writer != nullptr)
            write();

        writer = nullptr;
    }

    /** Where in the file something new begins, because playback jumped or because sound was lost. */
    struct Start { juce::int64 sample = 0; double songSeconds = 0.0; };

    /** Audio thread. */
    void add (const float* const* input, int numSamples, const LiveClock::Reading& clock)
    {
        // The clock stands still when nothing plays.
        const bool isPlaying = clock.isPlaying && clock.time != lastTime;
        lastTime = clock.time;

        if (! isPlaying || interrupted || failed)
        {
            goesOn = false;
            return;
        }

        // What is heard now was made a little earlier, and what comes in now was played a little earlier.
        const auto now = clock.seconds - delay;
        const auto numPieces = pieceQueue.getFreeSpace();

        if (! goesOn || std::abs (now - expected) > 0.02)
        {
            if (numPieces == 0)
                return;

            pieceQueue.write (1).forEach ([&] (int i) { pieceAt[(size_t) i] = { numAdded, now }; });
            expected = now;
        }

        expected += numSamples / rate;
        goesOn = queue.getFreeSpace() >= numSamples;

        if (! goesOn)
            return;

        const auto scope = queue.write (numSamples);

        for (int c = 0; c < numChannels; ++c)
        {
            sound.copyFrom (c, scope.startIndex1, input[c], scope.blockSize1);

            if (scope.blockSize2 > 0)
                sound.copyFrom (c, scope.startIndex2, input[c] + scope.blockSize1, scope.blockSize2);
        }

        numAdded += numSamples;
    }

    /** Message thread. */
    void collectStarts()
    {
        pieceQueue.read (pieceQueue.getNumReady()).forEach ([this] (int i) { starts.push_back (pieceAt[(size_t) i]); });
    }

    std::unique_ptr<juce::AudioFormatWriter> writer;
    const juce::File file;
    const int numChannels;
    const double rate, delay;
    std::atomic<bool> interrupted { false }, failed { false };
    std::atomic<juce::int64> numWritten { 0 };
    std::vector<Start> starts;

    juce::AbstractFifo peakQueue { 4096 };
    std::vector<float> peaks;

private:
    void run() override
    {
        auto lastFlush = juce::Time::getMillisecondCounter();

        while (! threadShouldExit())
        {
            write();

            // A crash or a power cut then costs two seconds, not the whole file.
            if (const auto now = juce::Time::getMillisecondCounter(); now - lastFlush > 2000)
            {
                writer->flush();
                lastFlush = now;
            }

            wait (20);
        }
    }

    void write()
    {
        const auto scope = queue.read (queue.getNumReady());

        for (const auto [start, size] : { std::pair (scope.startIndex1, scope.blockSize1), std::pair (scope.startIndex2, scope.blockSize2) })
        {
            if (size == 0 || failed)
                continue;

            if (writer->writeFromAudioSampleBuffer (sound, start, size))
                numWritten += size;
            else
                failed = true;

            addPeaks (start, size);
        }
    }

    void addPeaks (int start, int size)
    {
        const auto length = juce::jmax (1, juce::roundToInt (rate / 100.0));

        for (int done = 0; done < size;)
        {
            const auto n = juce::jmin (size - done, length - inPeak);
            peak = juce::jmax (peak, sound.getMagnitude (start + done, n));
            done += n;
            inPeak += n;

            if (inPeak == length)
            {
                peakQueue.write (1).forEach ([this] (int i) { peaks[(size_t) i] = peak; });
                inPeak = 0;
                peak = 0.0f;
            }
        }
    }

    juce::AbstractFifo queue;
    juce::AudioBuffer<float> sound;

    // Only for the audio thread
    double lastTime = 0.0, expected = 0.0;
    bool goesOn = false;
    juce::int64 numAdded = 0;

    juce::AbstractFifo pieceQueue { 1024 };
    std::vector<Start> pieceAt;

    // Only for the thread that writes
    int inPeak = 0;
    float peak = 0.0f;
};

//==============================================================================
AudioRecorder::AudioRecorder (te::Engine& e, const LiveInput& l)
    : manager (e.getDeviceManager().deviceManager), engineDevices (e.getDeviceManager()), live (l), meter (manager.getInputLevelGetter())
{
}

AudioRecorder::~AudioRecorder()     { stop(); }

juce::StringArray AudioRecorder::getDevices() const
{
    auto* type = manager.getCurrentDeviceTypeObject();
    return type != nullptr ? type->getDeviceNames (true) : juce::StringArray();
}

bool AudioRecorder::isOpen() const
{
    auto* device = manager.getCurrentAudioDevice();
    return device != nullptr && device->isOpen() && device->getActiveInputChannels().countNumberOfSetBits() > 0;
}

int AudioRecorder::getNumChannels() const
{
    auto* device = manager.getCurrentAudioDevice();
    return device != nullptr ? device->getInputChannelNames().size() : 0;
}

float AudioRecorder::getLevel()     { return isOpen() ? (float) meter->getCurrentLevel() : 0.0f; }

juce::Result AudioRecorder::open (const Input& input)
{
    const auto before = manager.getAudioDeviceSetup();
    auto setup = before;
    auto* type = manager.getCurrentDeviceTypeObject();

    if (type == nullptr || manager.getCurrentAudioDevice() == nullptr)
        return juce::Result::fail (juce::String::fromUTF8 ("Fant ikke noe lydkort. Velg et under Valg > Lydenhet."));

    const auto names = type->getDeviceNames (true);

    // A sound card with one name for both has its own inputs. Another card would run on another clock.
    setup.inputDeviceName = names.contains (input.device) ? input.device
                             : ! type->hasSeparateInputsAndOutputs() ? before.outputDeviceName
                             : names[juce::jmax (0, type->getDefaultDeviceIndex (true))];
    setup.useDefaultInputChannels = false;

    const auto tryChannels = [&] (int first, int count)
    {
        setup.inputChannels.clear();
        setup.inputChannels.setRange (first, count, true);

        if (setup == manager.getAudioDeviceSetup() && isOpen())
            return juce::String();

        // Not the user's choice of sound card, so it is not saved, and the microphone is not opened the next time.
        const auto error = manager.setAudioDeviceSetup (setup, false);
        return error.isNotEmpty() || isOpen() ? error : juce::String::fromUTF8 ("Lydkortet har ingen inngang som er i bruk.");
    };

    auto error = names.isEmpty() ? juce::String::fromUTF8 ("Fant ingen mikrofon eller annen inngang.") : tryChannels (input.channel, input.stereo ? 2 : 1);

    // Another card than when the channel was chosen
    if (error.isNotEmpty() && ! names.isEmpty() && (input.channel > 0 || input.stereo))
        error = tryChannels (0, 1);

    if (error.isNotEmpty())
        manager.setAudioDeviceSetup (before, false);

    // The engine finds out now. Later, it would stop the song in the middle of the count-in.
    manager.dispatchPendingMessages();
    engineDevices.dispatchPendingUpdates();
    return error.isEmpty() ? juce::Result::ok() : juce::Result::fail (error);
}

void AudioRecorder::close()
{
    if (! isOpen())
        return;

    stop();
    auto setup = manager.getAudioDeviceSetup();
    setup.inputChannels.clear();
    setup.useDefaultInputChannels = false;

    if (auto* type = manager.getCurrentDeviceTypeObject(); type != nullptr && type->hasSeparateInputsAndOutputs())
        setup.inputDeviceName = {};

    manager.setAudioDeviceSetup (setup, false);
    manager.dispatchPendingMessages();
    engineDevices.dispatchPendingUpdates();
}

//==============================================================================
juce::Result AudioRecorder::start (const juce::File& target, double delay)
{
    stop();
    auto* device = manager.getCurrentAudioDevice();

    if (! isOpen())
        return juce::Result::fail (juce::String::fromUTF8 ("Inngangen er ikke åpen."));

    const auto numChannels = juce::jmin (2, device->getActiveInputChannels().countNumberOfSetBits());
    const auto rate = device->getCurrentSampleRate();

    if (const auto made = target.getParentDirectory().createDirectory(); made.failed())
        return made;

    std::unique_ptr<juce::OutputStream> stream = target.createOutputStream();

    if (stream == nullptr)
        return juce::Result::fail (juce::String::fromUTF8 ("Kan ikke skrive til ") + target.getFullPathName());

    juce::WavAudioFormat format;
    auto writer = format.createWriterFor (stream, juce::AudioFormatWriterOptions().withSampleRate (rate).withNumChannels (numChannels).withBitsPerSample (24));

    if (writer == nullptr)
        return juce::Result::fail (juce::String::fromUTF8 ("Kan ikke lage lydfilen."));

    take = std::make_unique<Take> (std::move (writer), target, numChannels, rate, delay + device->getInputLatencyInSamples() / rate);

    // Last in the list, so that the engine has set the clock for the same block before we are called.
    manager.addAudioCallback (this);
    return juce::Result::ok();
}

std::vector<AudioRecorder::Piece> AudioRecorder::stop()
{
    if (take == nullptr)
        return {};

    manager.removeAudioCallback (this);     // it is never called again after this
    take->finish();
    take->collectStarts();

    std::vector<Piece> pieces;
    const auto total = take->numWritten.load();

    for (size_t i = 0; i < take->starts.size(); ++i)
    {
        const auto from = take->starts[i].sample, to = juce::jmin (total, i + 1 < take->starts.size() ? take->starts[i + 1].sample : total);

        if (to > from)
            pieces.push_back ({ take->starts[i].songSeconds, (double) from / take->rate, (double) (to - from) / take->rate });
    }

    if (pieces.empty())
        take->file.deleteFile();

    take = nullptr;
    return pieces;
}

bool AudioRecorder::isInterrupted() const       { return take != nullptr && take->interrupted; }
bool AudioRecorder::hasFailed() const           { return take != nullptr && take->failed; }
double AudioRecorder::getSeconds() const        { return take != nullptr ? (double) take->numWritten.load() / take->rate : 0.0; }

std::vector<float> AudioRecorder::takePeaks()
{
    std::vector<float> result;

    if (take != nullptr)
        take->peakQueue.read (take->peakQueue.getNumReady()).forEach ([&] (int i) { result.push_back (take->peaks[(size_t) i]); });

    return result;
}

void AudioRecorder::audioDeviceStopped()
{
    if (take != nullptr)
        take->interrupted = true;
}

void AudioRecorder::audioDeviceIOCallbackWithContext (const float* const* input, int numInputs, float* const* output, int numOutputs, int numSamples,
                                                      const juce::AudioIODeviceCallbackContext&)
{
    for (int c = 0; c < numOutputs; ++c)
        if (output[c] != nullptr)
            juce::FloatVectorOperations::clear (output[c], numSamples);

    // The list of inputs can have holes in it.
    const float* used[2] {};
    int found = 0;

    for (int c = 0; c < numInputs && found < take->numChannels; ++c)
        if (input[c] != nullptr)
            used[found++] = input[c];

    if (found == take->numChannels)
        take->add (used, numSamples, live.getClock());
}
}

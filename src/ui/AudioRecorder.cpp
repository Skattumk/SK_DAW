// SPDX-License-Identifier: AGPL-3.0-only
#include "AudioRecorder.h"

namespace ui
{
static void repairLength (const juce::File&);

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

        if (failed)
            repairLength (file);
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
    std::vector<Piece> takePieces()
    {
        std::vector<Piece> result;
        pieceQueue.read (pieceQueue.getNumReady()).forEach ([&] (int i) { result.push_back ({ pieceAt[(size_t) i].songSeconds, (double) pieceAt[(size_t) i].sample / rate }); });
        return result;
    }

    std::unique_ptr<juce::AudioFormatWriter> writer;
    const juce::File file;
    const int numChannels;
    const double rate, delay;
    std::atomic<bool> interrupted { false }, failed { false };
    std::atomic<juce::int64> numWritten { 0 };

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

/** When the disk is full, the file says that it is longer than it is, and nothing can read it. */
static void repairLength (const juce::File& file)
{
    juce::FileInputStream in (file);
    juce::int64 dataAt = 0;

    if (! in.openedOk() || (juce::uint32) in.readInt() != 0x46464952)       // "RIFF"
        return;

    in.setPosition (12);

    while (! in.isExhausted() && dataAt == 0)
    {
        const auto name = (juce::uint32) in.readInt();
        const auto length = (juce::uint32) in.readInt();

        if (name == 0x61746164)         // "data"
            dataAt = in.getPosition();
        else
            in.setPosition (in.getPosition() + length + (length & 1));
    }

    const auto size = file.getSize();

    if (dataAt == 0 || size <= dataAt || size > 0xffffffffll)
        return;

    if (juce::FileOutputStream out (file); out.openedOk())
    {
        out.setPosition (4);
        out.writeInt ((int) (juce::uint32) (size - 8));
        out.setPosition (dataAt - 4);
        out.writeInt ((int) (juce::uint32) ((size - dataAt) / 6 * 6));      // whole samples: 24 bits, one or two channels
    }
}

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
        return juce::Result::fail (juce::String::fromUTF8 ("No audio device found. Select one under Options > Audio settings."));

    const auto names = type->getDeviceNames (true);

    // A sound card with one name for both has its own inputs. Another card would run on another clock.
    setup.inputDeviceName = names.contains (input.device) ? input.device
                             : ! type->hasSeparateInputsAndOutputs() ? before.outputDeviceName
                             : names.contains (before.inputDeviceName) ? before.inputDeviceName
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
        return error.isNotEmpty() || isOpen() ? error : juce::String::fromUTF8 ("The audio device has no active input.");
    };

    auto error = names.isEmpty() ? juce::String::fromUTF8 ("No microphone or other input found.") : tryChannels (input.channel, input.stereo ? 2 : 1);

    // Another card than when the channel was chosen
    if (error.isNotEmpty() && ! names.isEmpty() && (input.channel > 0 || input.stereo))
        error = tryChannels (0, 1);

    if (error.isNotEmpty())
        restoreOutput();

    if (error.isEmpty() && ! std::exchange (isOurs, true))
    {
        inputBefore = before.inputDeviceName;
        channelsBefore = before.inputChannels;
    }

    // The engine finds out now. Later, it would stop the song in the middle of the count-in.
    manager.dispatchPendingMessages();
    engineDevices.dispatchPendingUpdates();
    return error.isEmpty() ? juce::Result::ok() : juce::Result::fail (error);
}

void AudioRecorder::close()
{
    stop();

    if (std::exchange (isOurs, false) && isOpen())
    {
        auto setup = manager.getAudioDeviceSetup();
        setup.inputChannels = channelsBefore;
        setup.useDefaultInputChannels = false;
        setup.inputDeviceName = inputBefore;
        manager.setAudioDeviceSetup (setup, false);
    }

    restoreOutput();
}

void AudioRecorder::restoreOutput()
{
    const auto works = [this] { auto* device = manager.getCurrentAudioDevice(); return device != nullptr && device->isOpen() && device->isPlaying(); };

    if (! works())
        openOutputOnly();

    // The output that was chosen is gone too.
    if (! works())
        manager.initialiseWithDefaultDevices (0, 2);

    manager.dispatchPendingMessages();
    engineDevices.dispatchPendingUpdates();
}

void AudioRecorder::openOutputOnly()
{
    auto setup = manager.getAudioDeviceSetup();
    setup.inputChannels.clear();
    setup.useDefaultInputChannels = false;

    if (auto* type = manager.getCurrentDeviceTypeObject(); type != nullptr && type->hasSeparateInputsAndOutputs())
        setup.inputDeviceName = {};

    // With the same settings as now, JUCE would not even try.
    if (auto* device = manager.getCurrentAudioDevice(); device != nullptr && ! device->isPlaying())
        manager.closeAudioDevice();

    manager.setAudioDeviceSetup (setup, false);
}

//==============================================================================
juce::Result AudioRecorder::start (const juce::File& target, double delay)
{
    stop();
    lastPieces.clear();
    auto* device = manager.getCurrentAudioDevice();

    if (! isOpen())
        return juce::Result::fail (juce::String::fromUTF8 ("The input is not open."));

    const auto numChannels = juce::jmin (2, device->getActiveInputChannels().countNumberOfSetBits());
    const auto rate = device->getCurrentSampleRate();

    if (const auto made = target.getParentDirectory().createDirectory(); made.failed())
        return made;

    std::unique_ptr<juce::OutputStream> stream = target.createOutputStream();

    if (stream == nullptr)
        return juce::Result::fail (juce::String::fromUTF8 ("Cannot write to ") + target.getFullPathName());

    juce::WavAudioFormat format;
    auto writer = format.createWriterFor (stream, juce::AudioFormatWriterOptions().withSampleRate (rate).withNumChannels (numChannels).withBitsPerSample (24));

    if (writer == nullptr)
        return juce::Result::fail (juce::String::fromUTF8 ("Cannot create the audio file."));

    take = std::make_unique<Take> (std::move (writer), target, numChannels, rate, delay + device->getInputLatencyInSamples() / rate);

    // JUCE always calls the engine first, because it was there first. So the clock is from the same block when we are called.
    manager.addAudioCallback (this);
    return juce::Result::ok();
}

double AudioRecorder::stop()
{
    if (take == nullptr)
        return 0.0;

    manager.removeAudioCallback (this);     // it is never called again after this
    take->finish();
    lastPieces = take->takePieces();
    const auto seconds = getSeconds();
    take = nullptr;
    return seconds;
}

std::vector<AudioRecorder::Piece> AudioRecorder::takePieces()
{
    return take != nullptr ? take->takePieces() : std::exchange (lastPieces, {});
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

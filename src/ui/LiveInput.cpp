// SPDX-License-Identifier: AGPL-3.0-only
#include "LiveInput.h"
#include "song/SilentPlugin.h"

namespace ui
{
namespace
{
    struct InputPlugin : SilentPlugin
    {
        explicit InputPlugin (te::PluginCreationInfo info) : SilentPlugin (info) {}
        ~InputPlugin() override                                     { notifyListenersOfDeletion(); }

        static constexpr const char* xmlTypeName = "skdawInput";
        static const char* getPluginName()                          { return "Live input"; }

        juce::String getName() const override                       { return getPluginName(); }
        juce::String getPluginType() override                       { return xmlTypeName; }
        bool takesMidiInput() override                              { return true; }
        void initialise (const te::PluginInitialisationInfo&) override      { lastBlock = 0.0; }

        void applyToBuffer (const te::PluginRenderContext& fc) override
        {
            if (queue == nullptr || fc.bufferForMidiMessages == nullptr || fc.isRendering)
                return;

            // Each note is as far into this block as it came after the start of the one before. That is a fixed delay of
            // one block, instead of one that changes from note to note.
            const auto now = juce::Time::getMillisecondCounterHiRes();
            const auto length = fc.bufferNumSamples / juce::jmax (1.0, sampleRate);

            // WheelPlayer comes next. It is new whenever the instrument is, so it is told again and again about a wheel that is up.
            if (queue->bend != 8192)
                fc.bufferForMidiMessages->addMidiMessage (juce::MidiMessage::pitchWheel (WheelPlayer::standing, queue->bend), 0.0, {});

            if (queue->modulation != 0)
                fc.bufferForMidiMessages->addMidiMessage (juce::MidiMessage::controllerEvent (WheelPlayer::standing, 1, queue->modulation), 0.0, {});

            queue->take ([&] (const juce::MidiMessage& m, double time)
            {
                if (m.isPitchWheel())
                    queue->bend = m.getPitchWheelValue();

                if (m.isControllerOfType (1))
                    queue->modulation = m.getControllerValue();

                // Played while there was no sound card. Nobody wants to hear all of it at once.
                if (m.isNoteOn() && now - time > 1000.0)
                    return;

                const auto offset = lastBlock > 0.0 ? (time - lastBlock) / 1000.0 : 0.0;
                fc.bufferForMidiMessages->addMidiMessage (m, juce::jlimit (0.0, length * 0.99, offset), {});
            });

            lastBlock = now;
        }

        std::shared_ptr<LiveQueue> queue;
        double lastBlock = 0.0;
    };

    struct ClockPlugin : SilentPlugin
    {
        explicit ClockPlugin (te::PluginCreationInfo info) : SilentPlugin (info) {}
        ~ClockPlugin() override                                     { notifyListenersOfDeletion(); }

        static constexpr const char* xmlTypeName = "skdawClock";
        static const char* getPluginName()                          { return "Clock"; }

        juce::String getName() const override                       { return getPluginName(); }
        juce::String getPluginType() override                       { return xmlTypeName; }

        void applyToBuffer (const te::PluginRenderContext& fc) override
        {
            if (clock != nullptr && ! fc.isRendering)
                clock->write ({ fc.editTime.getStart().inSeconds(), juce::Time::getMillisecondCounterHiRes(), fc.isPlaying });
        }

        std::shared_ptr<LiveClock> clock;
    };

}

//==============================================================================
void LiveQueue::add (const juce::MidiMessage& m, double time)
{
    if (m.getRawDataSize() > 3)
        return;

    const std::scoped_lock l (writers);
    const auto scope = fifo.write (1);
    scope.forEach ([&] (int i)
    {
        auto& item = items[(size_t) i];
        item.size = m.getRawDataSize();
        item.time = time;
        std::copy_n (m.getRawData(), item.size, item.bytes);
    });
}

void LiveClock::write (const Reading& r)
{
    version.fetch_add (1);
    seconds = r.seconds;
    time = r.time;
    playing = r.isPlaying;
    version.fetch_add (1);
}

LiveClock::Reading LiveClock::read() const
{
    for (;;)
    {
        const auto before = version.load();
        const Reading r { seconds, time, playing };

        if ((before & 1) == 0 && version.load() == before)
            return r;
    }
}

//==============================================================================
LiveQueue& LiveInput::getQueue (int channel)
{
    while ((int) queues.size() <= channel)
        queues.push_back (std::make_shared<LiveQueue>());

    return *queues[(size_t) channel];
}

void LiveInput::send (int channel, const juce::MidiMessage& m, double time)
{
    getQueue (channel).add (m, time);

    if (! m.isNoteOnOrOff())
        return;

    sounding.set ((size_t) m.getNoteNumber(), m.isNoteOn());

    // A key that is lifted with the pedal down goes on sounding, and that is what should be recorded.
    if (m.isNoteOff() && isPedalDown)
        sustained.insert ({ channel, m.getNoteNumber() });
    else
        addEvent (time, channel, m.getNoteNumber(), m.isNoteOn() ? m.getVelocity() : 0);
}

void LiveInput::addEvent (double time, int channel, int pitch, int velocity)
{
    sustained.erase ({ channel, pitch });
    add ({ time, channel, pitch, velocity });
}

void LiveInput::add (const Event& e)
{
    if (events.size() < 10000)
        events.push_back (e);
}

void LiveInput::setChannel (int channel)
{
    const std::scoped_lock l (lock);

    if (channel < 0 || channel == current)
        return;

    // The foot may still be on the pedal, but the old channel will not hear when it is lifted.
    const auto now = juce::Time::getMillisecondCounterHiRes();
    getQueue (current).add (juce::MidiMessage::controllerEvent (1, 64, 0), now);

    // The wheels stay where they are on the keyboard, so they follow along.
    for (auto& [wheel, value] : wheels)
        if (value != 0.0)
        {
            getQueue (current).add (WheelPlayer::toMessage (wheel, 0.0, WheelPlayer::standing), now);
            getQueue (channel).add (WheelPlayer::toMessage (wheel, value, WheelPlayer::standing), now);
            add ({ now, current, 0, 0, wheel, 0.0, false });
            add ({ now, channel, 0, 0, wheel, value, false });
        }

    current = channel;
}

void LiveInput::noteOn (int channel, int pitch, int velocity)
{
    const std::scoped_lock l (lock);
    send (channel, juce::MidiMessage::noteOn (1, pitch, (juce::uint8) juce::jlimit (1, 127, velocity)), juce::Time::getMillisecondCounterHiRes());
}

void LiveInput::noteOff (int channel, int pitch)
{
    const std::scoped_lock l (lock);
    send (channel, juce::MidiMessage::noteOff (1, pitch), juce::Time::getMillisecondCounterHiRes());
}

void LiveInput::allNotesOff()
{
    const std::scoped_lock l (lock);
    const auto now = juce::Time::getMillisecondCounterHiRes();

    for (auto& [pitch, channel] : std::exchange (held, {}))
        send (channel, juce::MidiMessage::noteOff (1, pitch), now);
}

void LiveInput::handleMessage (const juce::MidiMessage& original)
{
    // Our instruments listen to the first MIDI channel. A keyboard may send on any of them.
    auto m = original;
    const auto now = juce::Time::getMillisecondCounterHiRes();

    if (m.getChannel() > 0)
        m.setChannel (1);

    const std::scoped_lock l (lock);

    if (m.isNoteOn())
    {
        if (const auto old = held.find (m.getNoteNumber()); old != held.end())
            send (old->second, juce::MidiMessage::noteOff (1, m.getNoteNumber()), now);

        held[m.getNoteNumber()] = current;
        send (current, m, now);
    }
    else if (m.isNoteOff())
    {
        if (const auto it = held.find (m.getNoteNumber()); it != held.end())
        {
            send (it->second, m, now);
            held.erase (it);
        }
    }
    else if (m.isController() || m.isPitchWheel() || m.isChannelPressure() || m.isAftertouch())
    {
        if (const auto moved = WheelPlayer::fromMessage (m))
        {
            // Many wheels tremble a little when nobody touches them. That is heard, but it does not take the wheel from the song.
            auto& last = wheels[moved->first];
            const auto value = std::abs (moved->second) < 0.01 ? 0.0 : moved->second;

            if (std::abs (value - last) >= 0.004 || (value == 0.0 && last != 0.0))
            {
                last = value;
                add ({ now, current, 0, 0, moved->first, value });
            }
            else
            {
                m.setChannel (WheelPlayer::standing);
            }
        }

        send (current, m, now);

        if (m.isSustainPedalOn())
            isPedalDown = true;

        if (m.isSustainPedalOff() && std::exchange (isPedalDown, false))
            for (const auto ended = sustained; auto& [channel, pitch] : ended)
                addEvent (now, channel, pitch, 0);
    }
}

std::bitset<128> LiveInput::getHeldNotes()
{
    const std::scoped_lock l (lock);
    return sounding;
}

double LiveInput::getWheel (song::Wheel wheel)
{
    const std::scoped_lock l (lock);
    const auto it = wheels.find (wheel);
    return it != wheels.end() ? it->second : 0.0;
}

std::vector<LiveInput::Event> LiveInput::takeEvents()
{
    const std::scoped_lock l (lock);
    return std::exchange (events, {});
}

bool LiveInput::isDeviceOn (juce::PropertiesFile& settings, const juce::String& identifier)
{
    return ! juce::StringArray::fromLines (settings.getValue ("midiOff")).contains (identifier);
}

void LiveInput::setDeviceOn (juce::PropertiesFile& settings, const juce::String& identifier, bool on)
{
    auto off = juce::StringArray::fromLines (settings.getValue ("midiOff"));
    off.removeEmptyStrings();

    if (on)
        off.removeString (identifier);
    else
        off.addIfNotAlreadyThere (identifier);

    settings.setValue ("midiOff", off.joinIntoString ("\n"));
}

/** Not through juce::AudioDeviceManager: it does not open a keyboard again that was pulled out, and it would store
    the sound card that happens to be open as if the user had chosen it. */
void LiveInput::updateDevices (juce::PropertiesFile& settings)
{
    const auto available = juce::MidiInput::getAvailableDevices();

    const auto gone = std::erase_if (devices, [&] (auto& entry)
    {
        return ! isDeviceOn (settings, entry.first)
                || std::none_of (available.begin(), available.end(), [&] (auto& d) { return d.identifier == entry.first; });
    });

    for (auto& d : available)
        if (isDeviceOn (settings, d.identifier) && devices.count (d.identifier) == 0)
            if (auto input = juce::MidiInput::openDevice (d.identifier, this))
            {
                input->start();
                devices.emplace (d.identifier, std::move (input));
            }

    // Its keys and its pedal can have been down, and its wheels turned.
    if (gone > 0)
    {
        allNotesOff();
        restWheels();
    }
}

void LiveInput::restWheels()
{
    const std::scoped_lock l (lock);
    const auto now = juce::Time::getMillisecondCounterHiRes();

    for (auto& [wheel, value] : std::exchange (wheels, {}))
        if (value != 0.0)
        {
            getQueue (current).add (WheelPlayer::toMessage (wheel, 0.0, WheelPlayer::standing), now);
            add ({ now, current, 0, 0, wheel, 0.0, false });
        }
}

te::Plugin::Ptr LiveInput::createInput (te::Edit& edit, int channel)
{
    te::Plugin::Ptr plugin;

    if (auto* input = SilentPlugin::create<InputPlugin> (edit, plugin))
    {
        const std::scoped_lock l (lock);
        getQueue (channel);
        input->queue = queues[(size_t) channel];
    }

    return plugin;
}

te::Plugin::Ptr LiveInput::createClock (te::Edit& edit)
{
    te::Plugin::Ptr plugin;

    if (auto* p = SilentPlugin::create<ClockPlugin> (edit, plugin))
        p->clock = clock;

    return plugin;
}
}

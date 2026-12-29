// SPDX-License-Identifier: AGPL-3.0-only
#include "Actions.h"
#include "Panels.h"

namespace ui
{
void drawMeter (juce::Graphics& g, juce::Rectangle<int> r, float db, bool vertical)
{
    g.setColour (juce::Colour (0xff1a1b1d));
    g.fillRect (r);

    const auto length = vertical ? r.getHeight() : r.getWidth();
    const auto filled = (int) std::lround (theme::dbToPosition (db) * length);
    const auto amber = (int) std::lround (theme::dbToPosition (-6.0) * length), red = (int) std::lround (theme::dbToPosition (0.0) * length);

    // Two pixels on, one off, counted from the quiet end so that the segments stand still.
    for (int i = 0; i + 1 < filled; i += 3)
    {
        const auto low = juce::Colour (0xffa6a9ae), high = juce::Colour (0xffeceae4);
        g.setColour (i >= red ? theme::meterOver : i >= amber ? theme::meterHigh : low.interpolatedWith (high, (float) i / (float) juce::jmax (1, amber)));
        g.fillRect (vertical ? juce::Rectangle<int> (r.getX(), r.getBottom() - i - 2, r.getWidth(), 2)
                             : juce::Rectangle<int> (r.getX() + i, r.getY(), 2, r.getHeight()));
    }
}

juce::String describePosition (double beat)
{
    // The engine counts seconds, so a whole step can come back a hair too low.
    const auto step = (int) std::floor (beat * 4.0 + 0.01);
    return juce::String (step / 16 + 1) + "." + juce::String (step / 4 % 4 + 1) + "." + juce::String (step % 4 + 1);
}

TransportBar::TransportBar (Session& s) : session (s)
{
    stopButton = std::make_unique<KeyButton> (theme::Icon::stop, "Stopp", KeyButton::Style::raised);
    playButton = std::make_unique<KeyButton> (theme::Icon::play, "Spill av eller pause (mellomrom)", KeyButton::Style::raised);
    loopButton = std::make_unique<KeyButton> (theme::Icon::loop, "Gjenta");

    for (auto* b : { stopButton.get(), playButton.get(), loopButton.get(), &patternMode, &songMode })
        addAndMakeVisible (b);

    stopButton->onClick = [this] { session.stop(); };
    playButton->onClick = [this] { session.togglePlay(); };
    loopButton->onClick = [this] { session.setLooping (! session.isLooping()); };
    patternMode.onClick = [this] { session.setSongMode (false); };
    songMode.onClick = [this] { session.setSongMode (true); };

    addAndMakeVisible (master);
    master.setNormalisableRange (knobVolumeRange());
    master.setDoubleClickReturnValue (true, 0.0);
    master.textFromValueFunction = [] (double v) { return theme::describeDb (v) + " dB"; };
    master.onValueChange = [this] { session.change ([v = master.getValue()] (song::Song& s) { s.masterDb = v; }); };
    songChanged();

    session.addListener (this);
    selectionChanged();
}

TransportBar::~TransportBar()       { session.removeListener (this); }

void TransportBar::addMenu (const juce::String& name, std::function<juce::PopupMenu()> build)
{
    auto button = std::make_unique<KeyButton> (name, KeyButton::Style::flat);
    auto* b = button.get();
    builders.emplace_back (name, build);
    b->onClick = [b, build = std::move (build)] { build().showMenuAsync (juce::PopupMenu::Options().withTargetComponent (*b).withDeletionCheck (*b)); };
    addAndMakeVisible (*b);
    menus.push_back (std::move (button));

    // All of them in one, for a narrow window.
    allMenus.onClick = [this]
    {
        juce::PopupMenu all;

        for (auto& m : builders)
            all.addSubMenu (m.first, m.second());

        all.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (allMenus).withDeletionCheck (*this));
    };
    addChildComponent (allMenus);
    resized();
}

void TransportBar::resized()
{
    auto r = getLocalBounds().reduced (8, 0);
    const auto middle = [] (juce::Rectangle<int> a, int h) { return a.withSizeKeepingCentre (a.getWidth(), h); };
    int menuWidth = 0;

    for (auto& m : menus)
        menuWidth += m->getIdealWidth();

    // Centred controls need as much room to the left as to the right.
    const bool showAll = getWidth() >= 2 * menuWidth + 620;
    allMenus.setVisible (! showAll && ! menus.empty());

    for (auto& m : menus)
    {
        m->setVisible (showAll);

        if (showAll)
            m->setBounds (middle (r.removeFromLeft (m->getIdealWidth()), 28));
    }

    if (allMenus.isVisible())
        allMenus.setBounds (middle (r.removeFromLeft (allMenus.getIdealWidth()), 28));

    master.setBounds (middle (r.removeFromRight (46), 46));
    showCpu = getWidth() >= 940;
    r.removeFromRight (showCpu ? 60 : 6);
    loopButton->setBounds (middle (r.removeFromRight (32), 32));
    r.removeFromRight (12);

    // The middle group stays in the middle of the window as long as there is room for it. The display gives way first.
    const auto keysAndMode = 42 + 3 + 60 + 14 + 14 + 132, smallest = 104 + 90, more = 74, meter = 172;
    const auto room = r.getWidth() - 12 - keysAndMode - smallest;
    const bool showMore = room >= more, showMeter = room >= more + meter;
    const auto displayWidth = smallest + (showMore ? more : 0) + (showMeter ? meter : 0);
    const auto width = keysAndMode + displayWidth;
    auto x = juce::jmax (r.getX() + 12, getWidth() / 2 - width / 2);
    x = juce::jmin (x, juce::jmax (r.getX() + 12, r.getRight() - width));
    auto group = juce::Rectangle<int> (x, 0, width, getHeight());

    stopButton->setBounds (middle (group.removeFromLeft (42), 38));
    group.removeFromLeft (3);
    playButton->setBounds (middle (group.removeFromLeft (60), 38));
    group.removeFromLeft (14);
    display = middle (group.removeFromLeft (displayWidth), 44);
    tempoArea = display.withTrimmedLeft (104).withWidth (90);
    meterArea = showMeter ? display.withTrimmedLeft (display.getWidth() - 172) : juce::Rectangle<int>();
    group.removeFromLeft (14);
    modeArea = middle (group, 34);
    auto modes = modeArea.reduced (3);
    patternMode.setBounds (modes.removeFromLeft (72));
    songMode.setBounds (modes);
}

void TransportBar::songChanged()
{
    master.setValue (session.getSong().masterDb, juce::dontSendNotification);
    repaint();
}

void TransportBar::selectionChanged()
{
    loopButton->setToggleState (session.isLooping(), juce::dontSendNotification);
    patternMode.setToggleState (! session.isSongMode(), juce::dontSendNotification);
    songMode.setToggleState (session.isSongMode(), juce::dontSendNotification);
}

void TransportBar::playheadMoved()
{
    const auto beat = session.getPosition();
    const auto position = describePosition (beat);

    if (std::exchange (shownPosition, position) != position)
        repaint (display.withWidth (104));

    if (! meterArea.isEmpty())
        repaint (meterArea);

    if (const bool playing = session.isPlaying(); playButton->getToggleState() != playing)
    {
        playButton->litColour = theme::accent();
        playButton->setToggleState (playing, juce::dontSendNotification);
    }

    if (const auto cpu = juce::roundToInt (session.getCpuUsage() * 100.0f); std::abs (cpu - shownCpu) > 1 || (cpu == 0) != (shownCpu == 0))
    {
        shownCpu = cpu;
        repaint (master.getX() - 62, 0, 62, getHeight());
    }
}

void TransportBar::paint (juce::Graphics& g)
{
    theme::drawSatin (g, getLocalBounds());
    theme::drawWell (g, display.toFloat(), 5.0f);
    theme::drawWell (g, modeArea.toFloat(), 5.0f);

    auto r = display;
    g.setColour (juce::Colours::white);
    g.setFont (theme::font (24.0f));
    g.drawText (shownPosition, r.removeFromLeft (104).withTrimmedLeft (16), juce::Justification::centredLeft, false);

    const auto fact = [&] (juce::Rectangle<int> area, const juce::String& value, const juce::String& name)
    {
        g.setColour (juce::Colour (0xff1f2023));
        g.fillRect (area.getX(), area.getY() + 7, 1, area.getHeight() - 14);
        area = area.withTrimmedLeft (14).reduced (0, 5);
        g.setColour (theme::text);
        g.setFont (theme::font (14.0f, true));
        g.drawText (value, area.removeFromTop (18), juce::Justification::centredLeft, false);
        g.setColour (theme::textDim);
        g.setFont (theme::font (12.0f));
        g.drawText (name, area, juce::Justification::centredLeft, false);
    };
    fact (r.removeFromLeft (90), juce::String (session.getSong().bpm, 2).replaceCharacter ('.', ','), "Tempo");

    if (r.getWidth() >= 74 && r.getWidth() != 172)
        fact (r.removeFromLeft (74), "4/4", "Taktart");

    if (! meterArea.isEmpty())
    {
        g.setColour (juce::Colour (0xff1f2023));
        g.fillRect (meterArea.getX(), meterArea.getY() + 7, 1, meterArea.getHeight() - 14);

        for (int side = 0; side < 2; ++side)
            drawMeter (g, { meterArea.getX() + 14, meterArea.getCentreY() - 7 + side * 8, 144, 6 },
                       session.getLevel (session.getMasterIndex(), side), false);
    }

    if (! showCpu)
        return;

    g.setColour (theme::textDim);
    g.setFont (theme::font (12.0f));
    g.drawText ("CPU " + juce::String (shownCpu) + " %", master.getX() - 62, 0, 56, getHeight(), juce::Justification::centred, false);
}

void TransportBar::mouseMove (const juce::MouseEvent& e)
{
    setMouseCursor (tempoArea.contains (e.getPosition()) ? juce::MouseCursor::UpDownResizeCursor : juce::MouseCursor::NormalCursor);
}

void TransportBar::mouseDown (const juce::MouseEvent& e)
{
    tempoAtDragStart = tempoArea.contains (e.getPosition()) ? session.getSong().bpm : 0.0;

    if (tempoAtDragStart > 0.0)
        session.beginGesture();
}

void TransportBar::mouseDrag (const juce::MouseEvent& e)
{
    if (tempoAtDragStart <= 0.0)
        return;

    // Whole beats per minute, or hundredths with Shift.
    const auto distance = -e.getDistanceFromDragStartY();
    const auto bpm = e.mods.isShiftDown() ? tempoAtDragStart + distance * 0.01 : std::round (tempoAtDragStart + distance * 0.25);
    session.change ([bpm] (song::Song& s) { s.bpm = juce::jlimit (30.0, 300.0, bpm); });
}

void TransportBar::mouseDoubleClick (const juce::MouseEvent& e)
{
    if (! tempoArea.contains (e.getPosition()))
        return;

    actions::askForName (this, "Tempo", juce::String (session.getSong().bpm, 2).replaceCharacter ('.', ','), [this] (juce::String text)
    {
        if (const auto bpm = text.replaceCharacter (',', '.').getDoubleValue(); bpm > 0.0)
            session.change ([bpm] (song::Song& s) { s.bpm = juce::jlimit (30.0, 300.0, bpm); });
    });
}

void TransportBar::mouseUp (const juce::MouseEvent&)
{
    if (tempoAtDragStart > 0.0)
        session.endGesture();

    tempoAtDragStart = 0.0;
}
}

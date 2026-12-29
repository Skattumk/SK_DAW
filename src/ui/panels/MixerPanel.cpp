// SPDX-License-Identifier: AGPL-3.0-only
#include "ui/Panels.h"

namespace ui
{
namespace
{
    constexpr int stripWidth = 56, scaleWidth = 30, stripTop = 92, stripBottom = 62;

    /** Half a fader cap: the scale and the meters cover exactly the distance the cap can travel. */
    constexpr int faderMargin = 20;

    /** What there is room for in a strip this high. A low mixer drops the fader first, then the pan knob. */
    constexpr bool showsFader (int height)      { return height >= stripTop + stripBottom + 2 * faderMargin + 40; }
    constexpr bool showsPan (int height)        { return height >= 134; }
    constexpr bool showsValue (int height)      { return height >= 98; }

    /** One strip. The last one is the master, which has no solo. */
    class Strip : public juce::Component
    {
    public:
        Strip (Session& s, int i) : session (s), index (i), isMaster (i == s.getMasterIndex())
        {
            addAndMakeVisible (fader);
            fader.setSliderStyle (juce::Slider::LinearVertical);
            fader.setTextBoxStyle (juce::Slider::NoTextBox, true, 0, 0);
            fader.setNormalisableRange ({ -90.0, 6.0,
                                          [] (double, double, double p) { return theme::positionToDb (p); },
                                          [] (double, double, double v) { return theme::dbToPosition (v); } });
            fader.setDoubleClickReturnValue (true, 0.0);
            fader.setWantsKeyboardFocus (false);
            fader.setSliderSnapsToMousePosition (false);
            fader.onDragStart = [this] { session.beginGesture(); };
            fader.onDragEnd = [this] { session.endGesture(); };
            fader.onValueChange = [this]
            {
                if (isMaster)
                    session.change ([v = fader.getValue()] (song::Song& s) { s.masterDb = v; });
                else
                    change ([v = fader.getValue()] (song::Insert& in) { in.volumeDb = v; });

                repaint();
            };

            addAndMakeVisible (pan);
            pan.textFromValueFunction = describePan;
            pan.onValueChange = [this] { change ([v = pan.getValue()] (song::Insert& in) { in.pan = v; }); };

            addChildComponent (mute);
            addChildComponent (solo);
            mute.setVisible (! isMaster);
            solo.setVisible (! isMaster);
            mute.setTooltip ("Demp");
            solo.setTooltip ("Solo");
            mute.onClick = [this] { change ([] (song::Insert& in) { in.mute = ! in.mute; }); };
            solo.onClick = [this] { change ([] (song::Insert& in) { in.solo = ! in.solo; }); };
            update();
        }

        void update()
        {
            if (isMaster)
            {
                fader.setValue (session.getSong().masterDb, juce::dontSendNotification);
            }
            else
            {
                const auto& in = getInsert();
                fader.setValue (in.volumeDb, juce::dontSendNotification);
                pan.setValue (in.pan, juce::dontSendNotification);
                mute.setToggleState (in.mute, juce::dontSendNotification);
                solo.setToggleState (in.solo, juce::dontSendNotification);
            }

            repaint();
        }

        void updateMeter()
        {
            const std::array<float, 2> now { session.getLevel (index, 0), session.getLevel (index, 1) };

            if (std::exchange (shown, now) != now)
                repaint (meter.expanded (1));
        }

        void resized() override
        {
            auto r = getLocalBounds();
            pan.setBounds (r.getCentreX() - 15, 48, 30, 30);
            const auto body = r.withTrimmedTop (stripTop).withTrimmedBottom (stripBottom);
            meter = { 9, body.getY() + faderMargin, 11, body.getHeight() - 2 * faderMargin };
            fader.setBounds (20, body.getY(), stripWidth - 20, body.getHeight());
            mute.setBounds (r.getCentreX() - 21, r.getBottom() - 30, 20, 18);
            solo.setBounds (r.getCentreX() + 2, r.getBottom() - 30, 20, 18);
            fader.setVisible (showsFader (getHeight()));
            pan.setVisible (! isMaster && showsPan (getHeight()));
        }

        void paint (juce::Graphics& g) override
        {
            const bool selected = index == session.getInsert();
            const auto r = getLocalBounds();

            if (selected)
            {
                g.setGradientFill (juce::ColourGradient::vertical (juce::Colour (0xff37383c), 0.0f, juce::Colour (0xff2d2e31), (float) getHeight()));
                g.fillRect (r);
            }

            g.setColour (juce::Colours::black.withAlpha (0.28f));
            g.fillRect (r.withLeft (r.getRight() - 1));

            const auto chip = isMaster ? theme::textSoft : theme::tone (index).chip;
            g.setColour (chip);
            g.fillRect (r.withHeight (3));

            g.setColour (selected ? theme::textSoft : theme::textDim);
            g.setFont (theme::font (12.0f));
            g.drawText (isMaster ? juce::String ("Ut") : juce::String (index + 1), r.withY (8).withHeight (16), juce::Justification::centred, false);
            g.setColour (selected ? juce::Colours::white : theme::text);
            g.setFont (theme::font (12.0f, true));
            g.drawFittedText (isMaster ? juce::String ("Master") : juce::String::fromUTF8 (getInsert().name.c_str()), r.withY (25).withHeight (16).reduced (2, 0),
                              juce::Justification::centred, 1, 0.8f);

            if (showsFader (getHeight()))
            {
                theme::drawWell (g, meter.expanded (1, 2).toFloat(), 2.0f);

                for (int side = 0; side < 2; ++side)
                    drawMeter (g, { meter.getX() + 1 + side * 5, meter.getY(), 4, meter.getHeight() }, shown[(size_t) side], true);
            }

            if (! showsValue (getHeight()))
                return;

            g.setColour (theme::textSoft);
            g.setFont (theme::font (12.0f));
            g.drawText (theme::describeDb (fader.getValue()), r.withY (r.getBottom() - 54).withHeight (18), juce::Justification::centred, false);
        }

        void mouseDown (const juce::MouseEvent&) override       { session.selectInsert (index); }

    private:
        const song::Insert& getInsert() const       { return session.getSong().inserts[(size_t) index]; }

        void change (const std::function<void (song::Insert&)>& f)
        {
            session.change ([&] (song::Song& s) { f (s.inserts[(size_t) index]); });
        }

        Session& session;
        const int index;
        const bool isMaster;
        juce::Slider fader;
        Knob pan { session, "Pan", -1.0, 1.0, 0.0, true };
        SmallKey mute { "M", false }, solo { "S", true };
        juce::Rectangle<int> meter;
        std::array<float, 2> shown { -100.0f, -100.0f };
    };

    class MixerPanel : public Panel,
                       private Session::Listener
    {
    public:
        explicit MixerPanel (Session& s) : session (s)
        {
            view.setViewedComponent (&content, false);
            view.setScrollBarsShown (false, true);
            addAndMakeVisible (view);

            for (int i = 0; i <= session.getMasterIndex(); ++i)
            {
                strips.push_back (std::make_unique<Strip> (session, i));
                (i < session.getMasterIndex() ? (juce::Component&) content : *this).addAndMakeVisible (*strips.back());
            }

            session.addListener (this);
        }

        ~MixerPanel() override      { session.removeListener (this); }

        void resized() override
        {
            // The master keeps its place on the right while the others scroll.
            auto r = getLocalBounds().withTrimmedLeft (8 + scaleWidth).withTrimmedRight (8);
            const auto count = session.getMasterIndex();
            const auto needed = count * stripWidth;
            const bool scrolls = needed > r.getWidth() - stripWidth - 9;
            const auto height = r.getHeight() - (scrolls ? view.getScrollBarThickness() : 0);
            const auto viewWidth = juce::jmax (0, juce::jmin (needed, r.getWidth() - stripWidth - 9));

            view.setBounds (r.removeFromLeft (viewWidth));
            content.setSize (needed, height);

            for (int i = 0; i < count; ++i)
                strips[(size_t) i]->setBounds (i * stripWidth, 0, stripWidth, height);

            strips.back()->setBounds (r.getX() + 9, 0, stripWidth, height);
        }

        void paint (juce::Graphics& g) override
        {
            if (! showsFader (strips.back()->getHeight()))
                return;

            g.setColour (theme::textDim);
            g.setFont (theme::font (12.0f));
            const auto body = strips.back()->getLocalBounds().withTrimmedTop (stripTop + faderMargin).withTrimmedBottom (stripBottom + faderMargin);

            for (auto db : { 6, 0, -6, -12, -24, -48 })
                g.drawText ((db > 0 ? "+" : db < 0 ? theme::utf8 ("−") : juce::String()) + juce::String (std::abs (db)), 4,
                            body.getBottom() - juce::roundToInt (theme::dbToPosition (db) * body.getHeight()) - 8, scaleWidth, 16,
                            juce::Justification::centredRight, false);
        }

    private:
        void songChanged() override         { for (auto& s : strips) s->update(); }
        void selectionChanged() override    { for (auto& s : strips) s->repaint(); }
        void playheadMoved() override       { if (isShowing()) for (auto& s : strips) s->updateMeter(); }

        Session& session;
        juce::Component content;
        juce::Viewport view;
        std::vector<std::unique_ptr<Strip>> strips;
    };
}

std::unique_ptr<Panel> createMixerPanel (Session& s)    { return std::make_unique<MixerPanel> (s); }
}

// SPDX-License-Identifier: AGPL-3.0-only
#include "Pages.h"

#include <algorithm>
#include <numeric>

namespace
{
    constexpr int numTracks = 200, numClips = 5000, numMeters = 100;
    constexpr double songBars = 400.0, measureSeconds = 12.0;

    // Our own target: 16.7 ms per frame at 60 fps, plus 1 ms for normal display timing jitter.
    constexpr double limitMs = 17.7;

    struct ClipItem
    {
        double start = 0.0, length = 1.0;
        int seed = 0;
    };

    double percentile (std::vector<double> v, double p)
    {
        if (v.empty())
            return 0.0;

        std::sort (v.begin(), v.end());
        return v[(size_t) (p * (double) (v.size() - 1))];
    }

    class TimelinePage : public juce::Component
    {
    public:
        TimelinePage (std::function<void (juce::String)> callback, bool startImmediately)
            : onReport (std::move (callback))
        {
            setOpaque (true);
            juce::Random random (42);

            for (int i = 0; i < numClips; ++i)
                tracks[(size_t) (i % numTracks)].push_back ({ random.nextDouble() * (songBars - 8.0),
                                                              1.0 + random.nextInt (7), random.nextInt (1000) });

            addAndMakeVisible (start);
            start.setButtonText (juce::CharPointer_UTF8 ("Start måling"));
            start.onClick = [this] { startMeasuring(); };

            addAndMakeVisible (copy);
            copy.setButtonText ("Kopier resultat");
            copy.setEnabled (false);
            copy.onClick = [this] { juce::SystemClipboard::copyTextToClipboard (report); };

            vblank = juce::VBlankAttachment (this, [this] (double time) { onFrame (time); });

            if (startImmediately)
                startMeasuring();
        }

        void resized() override
        {
            auto top = getLocalBounds().reduced (16).removeFromTop (32);
            start.setBounds (top.removeFromLeft (120));
            top.removeFromLeft (8);
            copy.setBounds (top.removeFromLeft (130));
        }

        void paint (juce::Graphics& g) override
        {
            const auto begin = juce::Time::getMillisecondCounterHiRes();

            g.fillAll (theme::background);
            drawTimeline (g, getTimelineArea());
            drawMeters (g, getMeterArea());

            g.setColour (theme::text);
            g.setFont (15.0f);
            g.drawFittedText (getStatusText(), getLocalBounds().reduced (16).removeFromTop (32).withTrimmedLeft (280),
                              juce::Justification::centredLeft, 2);

            if (measuring)
            {
                const auto end = juce::Time::getMillisecondCounterHiRes();
                paintTimes.push_back (end - begin);

                if (lastPaint > 0.0)
                    intervals.push_back (begin - lastPaint);

                lastPaint = begin;
            }
        }

        void mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& wheel) override
        {
            if (measuring)
                return;

            if (e.mods.isCtrlDown())
                barWidth = juce::jlimit (2.0, 200.0, barWidth * (1.0 + wheel.deltaY));
            else if (e.mods.isShiftDown())
                scrollBar = juce::jlimit (0.0, songBars, scrollBar - wheel.deltaY * 400.0 / barWidth);
            else
                scrollTrack = juce::jlimit (0.0, (double) numTracks - 1.0, scrollTrack - wheel.deltaY * 12.0);
        }

    private:
        juce::Rectangle<int> getContentArea() const     { return getLocalBounds().withTrimmedTop (64); }
        juce::Rectangle<int> getMeterArea() const       { return getContentArea().removeFromBottom (130).reduced (16, 8); }
        juce::Rectangle<int> getTimelineArea() const    { return getContentArea().withTrimmedBottom (130); }

        void startMeasuring()
        {
            measuring = true;
            measureStart = lastPaint = 0.0;
            paintTimes.clear();
            intervals.clear();
            start.setEnabled (false);
        }

        void onFrame (double time)
        {
            now = time;

            if (measuring)
            {
                if (measureStart == 0.0)
                    measureStart = time;

                // Three stages: scroll sideways, zoom in and out, then show all 200 tracks at once.
                const auto elapsed = time - measureStart;
                const auto stage = elapsed / (measureSeconds / 3.0);
                const auto phase = stage - std::floor (stage);

                trackHeight = stage < 2.0 ? 34.0 : juce::jmax (3.0, getTimelineArea().getHeight() / (double) numTracks);
                scrollTrack = stage < 2.0 ? phase * 120.0 : 0.0;
                barWidth = stage < 1.0 ? 48.0 : 12.0 + 40.0 * (0.5 + 0.5 * std::sin (phase * juce::MathConstants<double>::twoPi));
                scrollBar = phase * 200.0;

                if (elapsed >= measureSeconds)
                    finishMeasuring();
            }

            repaint();
        }

        void finishMeasuring()
        {
            measuring = false;
            start.setEnabled (true);
            copy.setEnabled (true);
            trackHeight = 34.0;
            barWidth = 48.0;
            scrollTrack = 0.0;

            const auto p95 = percentile (intervals, 0.95);
            const auto passed = ! intervals.empty() && p95 <= limitMs;
            auto ms = [] (double v) { return juce::String (v, 2) + " ms"; };
            const auto average = intervals.empty() ? 0.0
                                                   : std::accumulate (intervals.begin(), intervals.end(), 0.0) / (double) intervals.size();
            double scale = 1.0;

            if (auto* display = juce::Desktop::getInstance().getDisplays().getDisplayForRect (getScreenBounds()))
                scale = display->scale;

            summary = juce::String (juce::CharPointer_UTF8 (passed ? "BESTÅTT" : "IKKE BESTÅTT"))
                        + ": 95 % av bildene innen " + ms (p95) + " (krav " + juce::String (limitMs, 1) + ")";

            report << (report.isEmpty() ? "" : "\n") << summary << "\n"
                   << "Snitt: " << juce::String (average > 0.0 ? 1000.0 / average : 0.0, 1) << " fps, " << (int) intervals.size() << " bilder\n"
                   << "Tid mellom bilder: median " << ms (percentile (intervals, 0.5)) << ", 99 % " << ms (percentile (intervals, 0.99))
                   << ", verst " << ms (percentile (intervals, 1.0)) << "\n"
                   << "Tid i paint(): median " << ms (percentile (paintTimes, 0.5)) << ", 95 % " << ms (percentile (paintTimes, 0.95)) << "\n"
                   << "Vindu: " << juce::roundToInt (getWidth() * scale) << "x" << juce::roundToInt (getHeight() * scale)
                   << " piksler, skalering " << juce::roundToInt (scale * 100.0) << " %\n"
                   << "Renderer: " << getRendererName() << "\n"
                   << "System: " << juce::SystemStats::getOperatingSystemName() << ", " << juce::SystemStats::getCpuModel() << "\n";

            juce::NullCheckedInvocation::invoke (onReport, report);
        }

        juce::String getRendererName() const
        {
            if (auto* peer = getPeer())
                return peer->getAvailableRenderingEngines()[peer->getCurrentRenderingEngine()];

            return "ukjent";
        }

        juce::String getStatusText() const
        {
            if (measuring)
                return juce::CharPointer_UTF8 ("Måler i 12 sekunder. Ikke rør vinduet.");

            if (summary.isNotEmpty())
                return summary;

            return "200 spor, 5 000 klipp, 100 meters. Maksimer vinduet og start.";
        }

        void drawTimeline (juce::Graphics& g, juce::Rectangle<int> area) const
        {
            juce::Graphics::ScopedSaveState state (g);
            g.reduceClipRegion (area);

            const auto firstTrack = (int) scrollTrack;
            const auto visibleBars = area.getWidth() / barWidth;

            for (int t = firstTrack; t < numTracks; ++t)
            {
                const auto y = (float) (area.getY() + (t - scrollTrack) * trackHeight);

                if (y > (float) area.getBottom())
                    break;

                const auto h = (float) trackHeight;

                if (t % 2 == 0)
                {
                    g.setColour (theme::panel);
                    g.fillRect ((float) area.getX(), y, (float) area.getWidth(), h);
                }

                for (const auto& clip : tracks[(size_t) t])
                    if (clip.start < scrollBar + visibleBars && clip.start + clip.length > scrollBar)
                        drawClip (g, clip, theme::forIndex (t),
                                  { (float) (area.getX() + (clip.start - scrollBar) * barWidth), y + 1.0f,
                                    (float) (clip.length * barWidth) - 1.0f, h - 2.0f });
            }

            g.setColour (theme::line);

            for (auto bar = (int) scrollBar; bar < scrollBar + visibleBars; ++bar)
                if (barWidth > 8.0 || bar % 4 == 0)
                    g.fillRect ((float) (area.getX() + (bar - scrollBar) * barWidth), (float) area.getY(), 1.0f, (float) area.getHeight());
        }

        void drawClip (juce::Graphics& g, const ClipItem& clip, juce::Colour colour, juce::Rectangle<float> r) const
        {
            g.setColour (colour.withAlpha (0.35f));

            if (r.getHeight() < 12.0f)
            {
                g.fillRect (r);
                return;
            }

            g.fillRoundedRectangle (r, 3.0f);
            g.setColour (colour);

            // Note preview: 16 notes per clip, sent to the renderer as one batch.
            juce::RectangleList<float> notes;
            const auto step = r.getWidth() / 16.0f;

            for (int i = 0; i < 16; ++i)
                notes.addWithoutMerging ({ r.getX() + (float) i * step, r.getY() + 13.0f + (float) ((clip.seed * (i + 3)) % 7) / 7.0f * (r.getHeight() - 17.0f),
                                           juce::jmax (1.0f, step * 0.8f), 2.0f });

            g.fillRectList (notes);

            if (r.getWidth() > 50.0f)
            {
                g.setColour (theme::text);
                g.setFont (11.0f);
                g.drawText ("Pattern " + juce::String (clip.seed % 40), r.reduced (4.0f, 0.0f).removeFromTop (13.0f),
                            juce::Justification::centredLeft, false);
            }
        }

        void drawMeters (juce::Graphics& g, juce::Rectangle<int> area) const
        {
            const auto w = (float) area.getWidth() / (float) numMeters;

            for (int i = 0; i < numMeters; ++i)
            {
                const auto level = (float) std::abs (std::sin (now * (1.5 + i % 7 * 0.4) + i));
                const juce::Rectangle<float> r ((float) area.getX() + (float) i * w, (float) area.getY(), w - 2.0f, (float) area.getHeight());
                g.setColour (theme::panel);
                g.fillRect (r);
                g.setColour (level > 0.92f ? juce::Colour (0xffff6b6b) : theme::accent);
                g.fillRect (r.withTrimmedTop (r.getHeight() * (1.0f - level)));
            }
        }

        std::function<void (juce::String)> onReport;
        std::array<std::vector<ClipItem>, numTracks> tracks;
        std::vector<double> intervals, paintTimes;
        juce::TextButton start, copy;
        juce::String report, summary;
        double now = 0.0, measureStart = 0.0, lastPaint = 0.0;
        double scrollBar = 0.0, scrollTrack = 0.0, barWidth = 48.0, trackHeight = 34.0;
        bool measuring = false;
        juce::VBlankAttachment vblank;
    };
}

std::unique_ptr<juce::Component> createTimelinePage (std::function<void (juce::String)> onReport, bool startImmediately)
{
    return std::make_unique<TimelinePage> (std::move (onReport), startImmediately);
}

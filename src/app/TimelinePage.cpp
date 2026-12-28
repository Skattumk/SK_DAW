// SPDX-License-Identifier: AGPL-3.0-only
#include "Pages.h"

#include <algorithm>
#include <array>

namespace
{
    constexpr int numTracks = 200, numClips = 5000, numMeters = 100;
    constexpr double songBars = 400.0;

    // Each scene runs this long. The first part is ignored while the renderer settles.
    constexpr double sceneSeconds = 3.0, warmUpSeconds = 0.4;

    // Our own target: 16.7 ms per frame at 60 fps, plus 1 ms for normal display timing jitter.
    constexpr double limitMs = 17.7;

    struct ClipItem
    {
        double start = 0.0, length = 1.0;
        int seed = 0;
    };

    /** The empty scene is the control: if that one drops frames too, our drawing is not the cause. */
    enum class Scene { empty, playback, scroll, zoom, allTracks };

    constexpr std::array scenes { Scene::empty, Scene::playback, Scene::scroll, Scene::zoom, Scene::allTracks };

    juce::String getSceneName (Scene scene)
    {
        switch (scene)
        {
            case Scene::empty:      return "Tomt vindu";
            case Scene::playback:   return "Avspilling";
            case Scene::scroll:     return "Scrolling";
            case Scene::zoom:       return "Zoom";
            case Scene::allTracks:  return "Alle 200 spor";
        }

        return {};
    }

    struct SceneResult
    {
        std::vector<double> intervals, paintTimes, frameTimes;
        int callbacks = 0, skipped = 0;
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
            const auto scene = getScene();

            g.fillAll (theme::background);

            if (scene != Scene::empty)
            {
                drawTimeline (g, getTimelineArea());
                drawMeters (g, getMeterArea());

                g.setColour (juce::Colours::white);
                g.fillRect (getPlayheadArea (now));
            }

            g.setColour (theme::text);
            g.setFont (15.0f);
            g.drawFittedText (getStatusText(), getLocalBounds().reduced (16).removeFromTop (32).withTrimmedLeft (280),
                              juce::Justification::centredLeft, 2);

            if (measuring)
                recordPaint (begin);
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

        Scene getScene() const                          { return measuring ? scenes[runIndex % scenes.size()] : Scene::scroll; }

        juce::Rectangle<int> getPlayheadArea (double time) const
        {
            const auto area = getTimelineArea();
            return { area.getX() + (int) std::fmod (time * 200.0, (double) juce::jmax (1, area.getWidth())), area.getY(), 2, area.getHeight() };
        }

        void startMeasuring()
        {
            auto* peer = getPeer();

            if (peer == nullptr)
            {
                startWhenReady = true;
                return;
            }

            // Measure the default renderer first, then the others for comparison.
            engines.clear();
            defaultEngine = peer->getCurrentRenderingEngine();
            engines.push_back (defaultEngine);

            for (int i = 0; i < peer->getAvailableRenderingEngines().size(); ++i)
                if (i != defaultEngine)
                    engines.push_back (i);

            results.assign (engines.size() * scenes.size(), {});
            runIndex = 0;
            measuring = true;
            start.setEnabled (false);
            beginRun();
        }

        void beginRun()
        {
            if (auto* peer = getPeer())
                if (const auto engine = engines[runIndex / scenes.size()]; peer->getCurrentRenderingEngine() != engine)
                    peer->setCurrentRenderingEngine (engine);

            runStart = lastPaint = 0.0;
            waitingForPaint = recording = false;
        }

        void recordPaint (double begin)
        {
            const auto end = juce::Time::getMillisecondCounterHiRes();
            waitingForPaint = false;

            if (recording)
            {
                auto& result = results[runIndex];
                result.paintTimes.push_back (end - begin);

                if (lastPaint > 0.0)
                    result.intervals.push_back (begin - lastPaint);

                // From the start of the display callback until the renderer has presented the frame,
                // so it also covers any wait for the GPU before paint() and the work after it.
                juce::MessageManager::callAsync ([safe = juce::Component::SafePointer<TimelinePage> (this), start = frameStart, run = runIndex]
                {
                    if (safe != nullptr && run < safe->results.size())
                        safe->results[run].frameTimes.push_back (juce::Time::getMillisecondCounterHiRes() - start);
                });
            }

            lastPaint = begin;
        }

        void onFrame (double time)
        {
            frameStart = juce::Time::getMillisecondCounterHiRes();
            const auto previous = now;
            now = time;

            if (startWhenReady)
            {
                startWhenReady = false;
                startMeasuring();
            }

            if (! measuring)
            {
                repaint();
                return;
            }

            if (runStart == 0.0)
                runStart = time;

            const auto elapsed = time - runStart;

            if (elapsed >= sceneSeconds)
            {
                if (++runIndex == results.size())
                    finishMeasuring();
                else
                    beginRun();

                repaint();
                return;
            }

            if (const auto shouldRecord = elapsed >= warmUpSeconds; shouldRecord != recording)
            {
                recording = shouldRecord;
                lastPaint = 0.0;
            }
            else if (recording)
            {
                ++results[runIndex].callbacks;

                // The previous frame was requested, but the renderer never got around to painting it.
                if (waitingForPaint)
                    ++results[runIndex].skipped;
            }

            waitingForPaint = true;
            const auto phase = elapsed / sceneSeconds;
            setView (48.0, 34.0, 0.0, 0.0);

            switch (getScene())
            {
                case Scene::empty:
                    break;

                case Scene::playback:
                    // What a DAW does most of the time: only the playhead and meters change.
                    repaint (getPlayheadArea (previous));
                    repaint (getPlayheadArea (now));
                    repaint (getMeterArea());
                    return;

                case Scene::scroll:
                    setView (48.0, 34.0, phase * 200.0, phase * 120.0);
                    break;

                case Scene::zoom:
                    setView (12.0 + 40.0 * (0.5 + 0.5 * std::sin (phase * juce::MathConstants<double>::twoPi)), 34.0, 100.0, 40.0);
                    break;

                case Scene::allTracks:
                    setView (24.0, juce::jmax (3.0, getTimelineArea().getHeight() / (double) numTracks), phase * 200.0, 0.0);
                    break;
            }

            repaint();
        }

        void setView (double newBarWidth, double newTrackHeight, double bar, double track)
        {
            barWidth = newBarWidth;
            trackHeight = newTrackHeight;
            scrollBar = bar;
            scrollTrack = track;
        }

        void finishMeasuring()
        {
            measuring = recording = false;
            start.setEnabled (true);
            copy.setEnabled (true);
            setView (48.0, 34.0, 0.0, 0.0);

            auto* peer = getPeer();
            const auto names = peer != nullptr ? peer->getAvailableRenderingEngines() : juce::StringArray();

            if (peer != nullptr)
                peer->setCurrentRenderingEngine (defaultEngine);

            auto ms = [] (double v) { return juce::String (v, 1).paddedLeft (' ', 7); };
            double scale = 1.0;

            if (auto* display = juce::Desktop::getInstance().getDisplays().getDisplayForRect (getScreenBounds()))
                scale = display->scale;

            juce::String table;
            int passed = 0;

            for (size_t i = 0; i < results.size(); ++i)
            {
                const auto& r = results[i];
                const auto p95 = percentile (r.intervals, 0.95);
                const auto ok = ! r.intervals.empty() && p95 <= limitMs;

                if (i < scenes.size() && ok)
                    ++passed;

                if (i % scenes.size() == 0)
                    table << "\n" << names[engines[i / scenes.size()]] << "\n"
                          << juce::String ("Scene").paddedRight (' ', 15) << "   p50    p95  verst  mistet  paint   hele\n";

                table << getSceneName (scenes[i % scenes.size()]).paddedRight (' ', 14)
                      << ms (percentile (r.intervals, 0.5)) << ms (p95) << ms (percentile (r.intervals, 1.0))
                      << (juce::String (100.0 * r.skipped / juce::jmax (1, r.callbacks), 1) + "%").paddedLeft (' ', 8)
                      << ms (percentile (r.paintTimes, 0.95)) << ms (percentile (r.frameTimes, 0.95))
                      << (ok ? "  OK" : "  FEIL") << "\n";
            }

            const auto total = (int) scenes.size();
            summary = juce::String (juce::CharPointer_UTF8 (passed == total ? "BESTÅTT" : "IKKE BESTÅTT"))
                        + ": " + juce::String (passed) + " av " + juce::String (total) + " scener innen kravet";

            report = summary + "\n"
                       + juce::String (juce::CharPointer_UTF8 ("Alle tider i ms. Krav: p95 på maks ")) + juce::String (limitMs, 1) + "\n"
                       + "Vindu: " + juce::String (juce::roundToInt (getWidth() * scale)) + "x" + juce::String (juce::roundToInt (getHeight() * scale))
                       + " piksler, skalering " + juce::String (juce::roundToInt (scale * 100.0)) + " %\n"
                       + "System: " + juce::SystemStats::getOperatingSystemName() + ", " + juce::SystemStats::getCpuModel() + "\n"
                       + table;

            juce::NullCheckedInvocation::invoke (onReport, report);
        }

        juce::String getStatusText() const
        {
            if (measuring)
                return juce::String (juce::CharPointer_UTF8 ("Måler ")) + getSceneName (getScene()) + " (" + juce::String ((int) runIndex + 1)
                         + "/" + juce::String ((int) results.size()) + juce::String (juce::CharPointer_UTF8 ("). Ikke rør vinduet."));

            if (summary.isNotEmpty())
                return summary;

            return "200 spor, 5 000 klipp, 100 meters. Maksimer vinduet og start.";
        }

        void drawTimeline (juce::Graphics& g, juce::Rectangle<int> area) const
        {
            juce::Graphics::ScopedSaveState state (g);
            g.reduceClipRegion (area);

            // Only the invalidated part needs drawing, for example a thin strip around the playhead.
            const auto dirty = g.getClipBounds().toFloat();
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

                if (y > dirty.getBottom() || y + h < dirty.getY())
                    continue;

                for (const auto& clip : tracks[(size_t) t])
                {
                    const juce::Rectangle<float> r ((float) (area.getX() + (clip.start - scrollBar) * barWidth), y + 1.0f,
                                                    (float) (clip.length * barWidth) - 1.0f, h - 2.0f);

                    if (r.getX() < dirty.getRight() && r.getRight() > dirty.getX())
                        drawClip (g, clip, theme::forIndex (t), r);
                }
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
        std::vector<SceneResult> results;       // one per renderer and scene
        std::vector<int> engines;
        juce::TextButton start, copy;
        juce::String report, summary;
        double frameStart = 0.0, now = 0.0, runStart = 0.0, lastPaint = 0.0;
        size_t runIndex = 0;
        int defaultEngine = 0;
        bool recording = false, waitingForPaint = false, startWhenReady = false;
        double scrollBar = 0.0, scrollTrack = 0.0, barWidth = 48.0, trackHeight = 34.0;
        bool measuring = false;
        juce::VBlankAttachment vblank;
    };
}

std::unique_ptr<juce::Component> createTimelinePage (std::function<void (juce::String)> onReport, bool startImmediately)
{
    return std::make_unique<TimelinePage> (std::move (onReport), startImmediately);
}

// SPDX-License-Identifier: AGPL-3.0-only
#pragma once

#include "Session.h"

namespace ui
{
    /** Writes the song, or the pattern in pattern mode, to a WAV file in the background.
        It has its own copy of everything, so the user can go on working. */
    class Export : private Session::Listener,
                   private juce::Timer
    {
    public:
        enum class End { cut, tail, loop };     ///< stop at the last bar, let the sound die out, or put the rest at the start

        struct Options
        {
            juce::File file;
            double sampleRate = 44100.0;
            int bitDepth = 24;                  ///< 16, 24 or 32 (floating point)
            End end = End::tail;
        };

        /** Must be made and deleted on the message thread. onDone is called there too, but never after it is deleted. */
        Export (Session&, const Options&, std::function<void (juce::Result)> onDone);
        ~Export() override;

        /** Below 0 while it waits for sounds to be stretched. */
        float getProgress() const;

    private:
        void begin();
        void finish (juce::Result);
        void finishLater (juce::Result);
        void timerCallback() override;
        void engineWillStop() override;

        Session* session;                       ///< nullptr when it is not needed any more
        const Options options;
        const int pattern;                      ///< -1 for the song
        std::vector<std::pair<std::string, std::shared_ptr<const stretcher::Copy>>> copies;     ///< and the names of the sounds

        std::function<void (juce::Result)> onDone;
        std::shared_ptr<bool> isAlive = std::make_shared<bool> (true);      ///< only used on the message thread
        song::Song song;
        juce::TemporaryFile temporary;
        std::unique_ptr<te::Edit> edit;
        std::unique_ptr<SongCompiler> compiler;
        std::shared_ptr<te::EditRenderer::Handle> handle;
    };
}

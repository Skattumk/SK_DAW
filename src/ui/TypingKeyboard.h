// SPDX-License-Identifier: AGPL-3.0-only
#pragma once

#include "Session.h"

namespace ui
{
    /** The computer's keyboard as a piano, for the selected channel. Z is C, S is C sharp, and so on. Q is C an octave higher. */
    class TypingKeyboard : private Session::Listener
    {
    public:
        explicit TypingKeyboard (Session& s) : session (s)      { session.addListener (this); }
        ~TypingKeyboard() override                              { session.removeListener (this); }

        bool isOn() const               { return on; }

        void setOn (bool b)
        {
            on = b;
            releaseAll();

            if (onChange != nullptr)
                onChange();
        }

        int getOctave() const           { return octave; }
        void setOctave (int o)          { releaseAll(); octave = juce::jlimit (0, 8, o); }

        /** True if the key is a piano key now. */
        bool handleKey (const juce::KeyPress& k)
        {
            const auto pitch = getPitch (k.getKeyCode());

            if (! on || pitch < 0 || k.getModifiers().isAnyModifierKeyDown())
                return false;

            // A key that is held down repeats itself.
            if (held.count (k.getKeyCode()) == 0)
            {
                held[k.getKeyCode()] = { session.getChannel(), pitch };
                session.getLiveInput().noteOn (session.getChannel(), pitch, 100);
            }

            return true;
        }

        /** Ends the notes whose keys are up. Windows does not say so when another program has the keyboard. */
        void update()
        {
            for (auto it = held.begin(); it != held.end();)
            {
                if (isDown (it->first))
                {
                    ++it;
                    continue;
                }

                session.getLiveInput().noteOff (it->second.first, it->second.second);
                it = held.erase (it);
            }
        }

        bool isPitchHeld (int pitch) const
        {
            return std::any_of (held.begin(), held.end(), [pitch] (auto& h) { return h.second.second == pitch; });
        }

        /** The semitone from the lowest key, or -1. */
        static int getSemitone (int keyCode)
        {
            static const juce::String lower ("ZSXDCVGBHNJM"), upper ("Q2W3ER5T6Y7UI9O0P");
            const auto letter = juce::String::charToString ((juce::juce_wchar) (keyCode >= 'a' && keyCode <= 'z' ? keyCode - 32 : keyCode));

            if (keyCode < '0' || keyCode > 'z')
                return -1;

            const auto low = lower.indexOf (letter), high = upper.indexOf (letter);
            return low >= 0 ? low : high >= 0 ? 12 + high : -1;
        }

        std::function<void()> onChange;
        std::function<bool (int keyCode)> isDown { [] (int code) { return juce::KeyPress::isKeyCurrentlyDown (code); } };    ///< for tests

    private:
        int getPitch (int keyCode) const
        {
            const auto semitone = getSemitone (keyCode);
            const auto pitch = octave * 12 + semitone;
            return semitone >= 0 && pitch < 128 ? pitch : -1;
        }

        void releaseAll()
        {
            for (auto& h : std::exchange (held, {}))
                session.getLiveInput().noteOff (h.second.first, h.second.second);
        }

        void playheadMoved() override       { update(); }
        void engineWillStop() override      { releaseAll(); }

        Session& session;
        bool on = false;
        int octave = 4;                                     ///< of Z. Q is middle C, which is C5.
        std::map<int, std::pair<int, int>> held;            ///< key -> channel and pitch
    };
}

// SPDX-License-Identifier: AGPL-3.0-only
#pragma once

#include "Session.h"
#include "Theme.h"

namespace ui
{
    /** What can be done with a part of a panel, for the line at the bottom of the window. */
    inline void setHint (juce::Component& c, const juce::String& text)     { c.getProperties().set ("hint", text); }

    /** The line at the bottom: what is under the mouse, and its value while it is turned. The sound card is on the right. */
    class HintBar : public juce::Component
    {
    public:
        explicit HintBar (te::Engine& e) : engine (e)      { setInterceptsMouseClicks (false, false); }

        /** Cheap enough for every frame. */
        void update()
        {
            auto source = juce::Desktop::getInstance().getMainMouseSource();
            const auto now = find (source.getComponentUnderMouse());
            const auto sound = describeDevice();

            if (now != hint || sound != device)
            {
                hint = now;
                device = sound;
                repaint();
            }
        }

        void paint (juce::Graphics& g) override
        {
            theme::drawSatin (g, getLocalBounds());
            auto r = getLocalBounds().reduced (12, 0);
            g.setFont (theme::font (12.0f));
            g.setColour (theme::textDim);
            g.drawText (device, r.removeFromRight (juce::jmin (r.getWidth() / 2, theme::textWidth (theme::font (12.0f), device) + 4)), juce::Justification::centredRight, true);
            g.setColour (theme::textSoft);
            g.drawText (hint, r, juce::Justification::centredLeft, true);
        }

        /** The nearest one with something to say, from the inside out. */
        static juce::String find (juce::Component* c)
        {
            for (; c != nullptr; c = c->getParentComponent())
            {
                if (auto* slider = dynamic_cast<juce::Slider*> (c); slider != nullptr && slider->getTitle().isNotEmpty())
                    return slider->getTitle() + ": " + slider->getTextFromValue (slider->getValue());

                if (auto* client = dynamic_cast<juce::TooltipClient*> (c))
                    if (const auto tip = client->getTooltip(); tip.isNotEmpty())
                        return tip.replaceCharacter ('\n', ' ');

                if (const auto text = c->getProperties()["hint"].toString(); text.isNotEmpty())
                    return text;
            }

            return {};
        }

    private:
        juce::String describeDevice() const
        {
            auto* d = engine.getDeviceManager().deviceManager.getCurrentAudioDevice();

            if (d == nullptr)
                return "No audio device";

            const auto rate = d->getCurrentSampleRate();
            return juce::String (rate / 1000.0, std::fmod (rate, 1000.0) == 0.0 ? 0 : 1) + theme::utf8 (" kHz  ·  ") + juce::String (d->getCurrentBufferSizeSamples())
                     + " samples (" + juce::String (rate > 0.0 ? d->getCurrentBufferSizeSamples() * 1000.0 / rate : 0.0, 1) + " ms)";
        }

        te::Engine& engine;
        juce::String hint, device;
    };
}

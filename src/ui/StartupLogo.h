// SPDX-License-Identifier: AGPL-3.0-only
#pragma once

#include <juce_gui_basics/juce_gui_basics.h>
#include <LogoData.h>

namespace ui
{
    class StartupLogo final : public juce::Component
    {
    public:
        void show()
        {
            image = juce::Drawable::createFromImageData (LogoData::logo_svg, LogoData::logo_svgSize);
            if (image == nullptr)
                return;

            centreWithSize (192, 192);
            using Peer = juce::ComponentPeer;
            addToDesktop (Peer::windowIsTemporary | Peer::windowIgnoresMouseClicks | Peer::windowIgnoresKeyPresses);

            if (auto* peer = getPeer())
            {
               #if JUCE_WINDOWS
                // Direct2D defers painting until the message thread returns from startup.
                peer->setCurrentRenderingEngine (0); // GDI for this window only
               #endif
                setVisible (true);
                peer->performAnyPendingRepaintsNow();
            }
        }

        void hide()
        {
            setVisible (false);
            removeFromDesktop();
        }

        void paint (juce::Graphics& g) override
        {
            if (image != nullptr)
                image->drawWithin (g, getLocalBounds().toFloat(), juce::RectanglePlacement::centred, 1.0f);
        }

    private:
        std::unique_ptr<juce::Drawable> image;
    };
}

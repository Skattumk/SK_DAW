// SPDX-License-Identifier: AGPL-3.0-only
#include "PluginWindows.h"
#include "Controls.h"
#include "Effects.h"

namespace ui
{
namespace
{
    /** The knobs of one of our own effects. */
    class EffectEditor : public juce::Component,
                         private Session::Listener
    {
    public:
        EffectEditor (Session& s, int pluginId, const effects::Effect& e) : session (s), id (pluginId), effect (e)
        {
            for (auto& control : effect.controls)
            {
                auto knob = std::make_unique<Knob> (session, theme::utf8 (control.name), control.low, control.high, control.normal, control.low < 0.0 && control.high > 0.0);
                knob->setNormalisableRange (effects::getRange (control));
                knob->setDoubleClickReturnValue (true, control.normal);
                knob->setPopupDisplayEnabled (false, false, nullptr);
                knob->onValueChange = [this, &control, k = knob.get()]
                {
                    session.change ([&, value = k->getValue()] (song::Song& song)
                    {
                        if (auto* p = song::findPlugin (song, id))
                            p->settings[control.id] = value;
                    });
                };

                if (control.parameter != nullptr)
                    knob->target = song::Target { song::Target::Kind::plugin, id, control.id };

                knob->onShownValueChange = [this] { repaint(); };
                knob->textFromValueFunction = [&control] (double v) { return effects::describe (control, v); };
                knob->toTyped = [&control] (double v) { return effects::toTyped (control, v); };
                knob->fromTyped = [&control] (double v) { return effects::fromTyped (control, v); };

                addAndMakeVisible (*knob);
                knobs.push_back (std::move (knob));
            }

            session.addListener (this);
            songChanged();
            const auto columns = juce::jmin (5, (int) knobs.size());
            setSize (juce::jmax (260, columns * cellWidth + 24), ((int) knobs.size() + columns - 1) / columns * cellHeight + 24);
        }

        ~EffectEditor() override        { session.removeListener (this); }

        void resized() override
        {
            for (int i = 0; i < (int) knobs.size(); ++i)
                knobs[(size_t) i]->setBounds (getCell (i).withSizeKeepingCentre (52, 52).translated (0, -4));
        }

        void paint (juce::Graphics& g) override
        {
            theme::drawSatin (g, getLocalBounds());

            for (int i = 0; i < (int) knobs.size(); ++i)
            {
                const auto cell = getCell (i);
                g.setFont (theme::font (12.0f));
                g.setColour (theme::textDim);
                g.drawFittedText (theme::utf8 (effect.controls[(size_t) i].name), cell.withHeight (18), juce::Justification::centred, 1, 0.8f);
                g.setColour (theme::text);
                g.setFont (theme::font (12.0f, true));
                g.drawText (effects::describe (effect.controls[(size_t) i], knobs[(size_t) i]->getShownValue()), cell.withTop (cell.getBottom() - 20), juce::Justification::centred, false);
            }
        }

    private:
        static constexpr int cellWidth = 92, cellHeight = 104;

        juce::Rectangle<int> getCell (int i) const
        {
            const auto columns = juce::jmin (5, (int) knobs.size());
            const auto left = (getWidth() - columns * cellWidth) / 2;
            return { left + i % columns * cellWidth, 12 + i / columns * cellHeight, cellWidth, cellHeight };
        }

        void songChanged() override
        {
            if (const auto* p = song::findPlugin (session.getSong(), id))
                for (size_t i = 0; i < knobs.size(); ++i)
                {
                    knobs[i]->setValue (effects::getValue (*p, effect.controls[i]), juce::dontSendNotification);
                    knobs[i]->getProperties().set ("lit", p->on);
                }

            repaint();
        }

        Session& session;
        const int id;
        const effects::Effect& effect;
        std::vector<std::unique_ptr<Knob>> knobs;
    };

    /** Where the plugin is, for the title: "Reverb - Insert 2". */
    juce::String describePlace (const song::Song& s, int id)
    {
        for (auto& c : s.channels)
            if (c.instrument && c.instrument->id == id)
                return juce::String::fromUTF8 (c.name.c_str());

        for (int i = 0; i < (int) s.inserts.size(); ++i)
            for (auto& p : s.inserts[(size_t) i].effects)
                if (p.id == id)
                    return juce::String::fromUTF8 (song::getInsertName (s, i).c_str());

        return "Master";
    }
}

//==============================================================================
class PluginWindows::Window : public juce::DocumentWindow,
                              private juce::AudioProcessorListener
{
public:
    Window (PluginWindows& o, const song::Plugin& p, te::Plugin::Ptr running)
        : DocumentWindow ({}, theme::satinBottom, closeButton, false), owner (o), id (p.id), plugin (std::move (running)),
          key ("window " + juce::String (p.uid.empty() ? p.type : p.uid))
    {
        const auto* effect = effects::find (p.type);
        const auto name = effect != nullptr ? theme::utf8 (effect->name) : juce::String::fromUTF8 (p.name.c_str());
        setName (name + " - " + describePlace (owner.session.getSong(), id));
        setUsingNativeTitleBar (true);
        getProperties().set ("staysWhenOwnerMoves", true);
        setAssociatedComponent (&owner.mainArea);

        if (effect != nullptr)
        {
            setContentOwned (new EffectEditor (owner.session, id, *effect), true);
        }
        else if (auto* external = dynamic_cast<te::ExternalPlugin*> (plugin.get()); external != nullptr && external->getAudioPluginInstance() != nullptr)
        {
            instance = external->getAudioPluginInstance();

            if (auto* editor = instance->createEditorAndMakeActive())
            {
                setContentOwned (editor, true);
                setResizable (editor->isResizable(), false);

                // So that the window keeps the shape of what is in it
                if (editor->isResizable() && editor->getConstrainer() != nullptr)
                    setConstrainer (&limits);
            }
            else
            {
                setContentOwned (new juce::GenericAudioProcessorEditor (*instance), true);
            }

            instance->addListener (this);
        }

        const auto place = juce::StringArray::fromTokens (owner.settings.getValue (key), " ", {});
        auto position = owner.mainArea.getScreenBounds().getCentre() - juce::Point<int> (getWidth() / 2, getHeight() / 2)
                          + juce::Point<int> (24, 24) * (int) owner.windows.size();

        if (place.size() == 2)
            position = { place[0].getIntValue(), place[1].getIntValue() };

        auto bounds = getBounds().withPosition (position);

        if (auto* display = juce::Desktop::getInstance().getDisplays().getDisplayForRect (bounds))
            bounds = bounds.constrainedWithin (display->userBounds.toNearestInt());

        setTopLeftPosition (bounds.getPosition());

        // On Windows, the content of a new window can lose the height of a title bar while the window is made. With a real frame it gets the right size.
        const auto wanted = getBounds();
        TopLevelWindow::addToDesktop();
        setBounds (wanted);
        setVisible (true);

        // SURR has an undo of its own, which needs the keys at once.
        if (p.type == "surr" && getContentComponent() != nullptr)
            getContentComponent()->grabKeyboardFocus();
    }

    ~Window() override
    {
        owner.settings.setValue (key, juce::String (getX()) + " " + juce::String (getY()));

        if (instance != nullptr)
            instance->removeListener (this);

        setConstrainer (nullptr);
        clearContentComponent();        // the editor goes before the plugin
    }

    /** False when the engine has made it again, for example after an undo. */
    bool isFor (const te::Plugin* running) const    { return running != nullptr && running == plugin.get(); }

    bool keyPressed (const juce::KeyPress& k) override
    {
        if (k == juce::KeyPress (juce::KeyPress::escapeKey))
            return closeButtonPressed(), true;

        // What is changed inside a plugin is not in the history of the song. Undo would take away something else.
        if (instance != nullptr && k.getModifiers().isCommandDown() && (k.getKeyCode() == 'z' || k.getKeyCode() == 'Z' || k.getKeyCode() == 'y' || k.getKeyCode() == 'Y'))
            return true;

        return owner.onKey != nullptr && owner.onKey (k);
    }

    void closeButtonPressed() override
    {
        // Not from inside its own callback.
        juce::MessageManager::callAsync ([safe = juce::Component::SafePointer<Window> (this)]
        {
            if (safe != nullptr)
                safe->owner.close (safe->id);
        });
    }

private:
    /** Not the meters and other outputs of a plugin, which change all the time. May be called on the audio thread. */
    void audioProcessorParameterChanged (juce::AudioProcessor* p, int index, float) override
    {
        const auto& parameters = p->getParameters();

        if (juce::isPositiveAndBelow (index, parameters.size()) && parameters[index]->isAutomatable())
        {
            ++owner.session.numPluginTouches;
            owner.session.lastTouched = ((juce::int64) id << 32) | index;
        }
    }

    void audioProcessorChanged (juce::AudioProcessor*, const ChangeDetails& details) override
    {
        if (details.programChanged || details.nonParameterStateChanged)
            ++owner.session.numPluginTouches;
    }

    /** The limits of the editor, with room for the frame of the window. */
    struct Limits : public juce::BorderedComponentBoundsConstrainer
    {
        explicit Limits (Window& w) : window (w) {}

        juce::ComponentBoundsConstrainer* getWrappedConstrainer() const override
        {
            auto* editor = dynamic_cast<juce::AudioProcessorEditor*> (window.getContentComponent());
            return editor != nullptr ? editor->getConstrainer() : nullptr;
        }

        juce::BorderSize<int> getAdditionalBorder() const override
        {
            const auto inside = window.getContentComponentBorder();
            const auto* peer = window.getPeer();

            if (const auto frame = peer != nullptr ? peer->getFrameSizeIfPresent() : juce::ComponentPeer::OptionalBorderSize())
                return frame->addedTo (inside);

            return inside;
        }

        Window& window;
    };

    Limits limits { *this };
    PluginWindows& owner;
    const int id;
    te::Plugin::Ptr plugin;             ///< keeps it alive as long as the window is open
    juce::AudioPluginInstance* instance = nullptr;
    const juce::String key;
};

PluginWindows::PluginWindows (Session& s, juce::PropertiesFile& f, juce::Component& m) : session (s), settings (f), mainArea (m)
{
    session.addListener (this);
}

PluginWindows::~PluginWindows()
{
    session.removeListener (this);
    closeAll();
}

void PluginWindows::show (int id)
{
    if (const auto it = windows.find (id); it != windows.end())
        return it->second->toFront (true);

    const auto* p = song::findPlugin (session.getSong(), id);

    if (p == nullptr)
        return;

    if (auto* running = session.getPlugin (id))
    {
        windows[id] = std::make_unique<Window> (*this, *p, running);
        return;
    }

    juce::AlertWindow::showAsync (juce::MessageBoxOptions().withIconType (juce::MessageBoxIconType::NoIcon).withTitle ("Plugin not found")
                                      .withMessage (juce::String::fromUTF8 (p->name.empty() ? p->type.c_str() : p->name.c_str())
                                                     + theme::utf8 (" is not installed on this computer, or it failed to load.\n\nIts settings are kept in the project. "
                                                                    "Install the plugin, then choose Options > Scan for VST3 plugins."))
                                      .withButton ("OK", 0).withAssociatedComponent (&mainArea), [] (int) {});
}

void PluginWindows::toggle (int id)
{
    if (isOpen (id))
        close (id);
    else
        show (id);
}

void PluginWindows::close (int id)
{
    // Out of the list first: a knob that is let go changes the song, and that comes back here.
    const auto closing = std::move (windows[id]);
    windows.erase (id);
}

void PluginWindows::closeAll()          { const auto closing = std::exchange (windows, {}); }

void PluginWindows::songChanged()
{
    std::vector<int> gone;

    for (auto& [id, window] : windows)
        if (! window->isFor (session.getPlugin (id)))
            gone.push_back (id);

    for (auto id : gone)
        close (id);
}
}

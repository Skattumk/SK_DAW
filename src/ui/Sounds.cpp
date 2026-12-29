// SPDX-License-Identifier: AGPL-3.0-only
#include "Sounds.h"

namespace sounds
{
namespace
{
    using Buffer = juce::AudioBuffer<float>;

    Buffer make (double seconds, const std::function<double (double t)>& f)
    {
        Buffer b (1, (int) (seconds * sampleRate));

        for (int i = 0; i < b.getNumSamples(); ++i)
            b.setSample (0, i, (float) f (i / sampleRate));

        return b;
    }

    Buffer noise (double seconds, int seed)
    {
        juce::Random random (seed);
        return make (seconds, [&] (double) { return random.nextDouble() * 2.0 - 1.0; });
    }

    void filter (Buffer& b, const juce::IIRCoefficients& c)
    {
        juce::IIRFilter f;
        f.setCoefficients (c);
        f.processSamples (b.getWritePointer (0), b.getNumSamples());
    }

    void shape (Buffer& b, const std::function<double (double t)>& gain)
    {
        for (int i = 0; i < b.getNumSamples(); ++i)
            b.setSample (0, i, (float) (b.getSample (0, i) * gain (i / sampleRate)));
    }

    void add (Buffer& b, const Buffer& other, float gain)
    {
        b.addFrom (0, 0, other, 0, 0, juce::jmin (b.getNumSamples(), other.getNumSamples()), gain);
    }

    /** Sets the loudest sample, and fades the last few milliseconds so that the end cannot click. */
    Buffer finish (Buffer b, float peak)
    {
        const auto loudest = b.getMagnitude (0, b.getNumSamples());

        if (loudest > 0.0f)
            b.applyGain (peak / loudest);

        const auto fade = juce::jmin (b.getNumSamples(), 240);
        b.applyGainRamp (b.getNumSamples() - fade, fade, 1.0f, 0.0f);
        return b;
    }

    /** A sine whose pitch falls from `from` + `to` Hz to `to` Hz. */
    Buffer sweep (double seconds, double to, double from, double speed)
    {
        double phase = 0.0;
        return make (seconds, [=] (double t) mutable
        {
            phase += (to + from * std::exp (-t * speed)) / sampleRate;
            return std::sin (phase * juce::MathConstants<double>::twoPi);
        });
    }

    Buffer cymbal (double seconds, double highPass, double decay, int seed)
    {
        // Six square waves that do not fit together sound like metal once the low end is gone.
        const double tones[] { 205.3, 304.4, 369.6, 522.7, 540.0, 800.0 };
        auto b = make (seconds, [&] (double t)
        {
            double v = 0.0;

            for (auto hz : tones)
                v += std::fmod (t * hz * 2.0, 1.0) < 0.5 ? 1.0 : -1.0;

            return v / 6.0;
        });
        add (b, noise (seconds, seed), 0.7f);
        filter (b, juce::IIRCoefficients::makeHighPass (sampleRate, highPass));
        filter (b, juce::IIRCoefficients::makeHighPass (sampleRate, highPass));
        shape (b, [decay] (double t) { return std::exp (-t * decay) * juce::jmin (1.0, t * 3000.0); });
        return b;
    }
}

Buffer create (const juce::String& id)
{
    if (id == "kick")
    {
        auto b = sweep (0.5, 44.0, 165.0, 34.0);
        shape (b, [] (double t) { return std::exp (-t * 6.5); });
        auto click = noise (0.02, 1);
        shape (click, [] (double t) { return std::exp (-t * 420.0); });
        add (b, click, 0.35f);

        for (int i = 0; i < b.getNumSamples(); ++i)
            b.setSample (0, i, std::tanh (b.getSample (0, i) * 1.8f));

        return finish (std::move (b), 0.85f);
    }

    if (id == "snare")
    {
        auto b = noise (0.28, 2);
        filter (b, juce::IIRCoefficients::makeHighPass (sampleRate, 900.0));
        shape (b, [] (double t) { return std::exp (-t * 17.0); });
        auto body = sweep (0.2, 185.0, 60.0, 60.0);
        shape (body, [] (double t) { return std::exp (-t * 24.0); });
        add (b, body, 0.65f);
        return finish (std::move (b), 0.6f);
    }

    if (id == "hat")        return finish (cymbal (0.09, 7000.0, 60.0, 3), 0.3f);
    if (id == "openhat")    return finish (cymbal (0.4, 6500.0, 11.0, 4), 0.28f);
    if (id == "crash")      return finish (cymbal (1.8, 4200.0, 2.6, 5), 0.4f);

    if (id == "clap")
    {
        auto b = noise (0.3, 6);
        filter (b, juce::IIRCoefficients::makeBandPass (sampleRate, 1500.0, 0.8));
        shape (b, [] (double t)
        {
            double v = t > 0.03 ? 0.8 * std::exp (-(t - 0.03) * 15.0) : 0.0;

            for (auto start : { 0.0, 0.011, 0.023 })
                if (t >= start)
                    v += std::exp (-(t - start) * 190.0);

            return v;
        });
        return finish (std::move (b), 0.55f);
    }

    if (id == "perc")
    {
        auto b = sweep (0.24, 320.0, 160.0, 45.0);
        shape (b, [] (double t) { return std::exp (-t * 18.0); });
        return finish (std::move (b), 0.5f);
    }

    if (id == "shaker")
    {
        auto b = noise (0.1, 7);
        filter (b, juce::IIRCoefficients::makeHighPass (sampleRate, 5200.0));
        shape (b, [] (double t) { return juce::jmin (1.0, t * 60.0) * std::exp (-t * 32.0); });
        return finish (std::move (b), 0.22f);
    }

    return {};
}
}

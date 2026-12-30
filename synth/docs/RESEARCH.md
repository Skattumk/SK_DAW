# Research

What was found before SURR was built, December 2026. Links go to pages that were read. What comes from experience and not from a page is marked *(own judgement)*.

## What people love, and what they do not

- **Depth pays off.** [MusicRadar](https://www.musicradar.com/reviews/tech/image-line-harmor-524081) praises Harmor for resynthesis, filters whose shape you draw, envelopes with many points, and its presets. Users on [KVR](https://www.kvraudio.com/product/harmor-by-image-line/reviews) add clean sound without aliasing, filtering inside the additive engine, unison per harmonic, and low CPU use.
- **The first hour is hard.** The same pages say: intimidating at first, unfamiliar words, "unorganized", hidden controls, not for beginners. So the power is not the problem. The way in is.
- **Old and still.** Image-Line's own [forum](https://forum.image-line.com/viewtopic.php?p=2002875) has users who want a new interface and a better workflow for both synths, because little has changed in years.
- CPU complaints were not found for Harmor. FM with many operators and unison is where it gets heavy *(own judgement)*, so we measure it.

## Engine: most sound for the effort

- **FM needs few parts for a lot of sound**, but the overtones come and go unevenly when the modulation grows. That is in the mathematics of FM. A [paper on modified FM](https://mural.maynoothuniversity.ie/id/eprint/4137/2/VL-Modified-FM-Synthesis.pdf) describes this, and limits the modulation by pitch to keep aliasing 90 dB down. We do the same in our own way: the modulation and the brightness are held back as the notes get higher, and the voices run at twice the sample rate.
- **Partials you can shape with a few strong controls** (slope, odd/even, comb, formant, brightness) give what a filter cannot. Read from tables, they cost almost nothing per note. Only stretched partials need a sine each.
- **An envelope on brightness** is the pluck in Harmor, and is worth more than a second filter *(own judgement)*.
- Unison with stereo spread, a vowel filter, noise as an operator, drive, chorus, echo and reverb cover what trap, house, synthwave and hyperpop ask for *(own judgement)*.

## Presets

- [Steinberg's guide for preset makers](https://steinbergmedia.github.io/halion-script-api/HALion-Tutorials-Guidelines/pages/HS-Preset-Guideline.html): always use the mod wheel, no preset may clip, keep the levels even, tune to A = 440, turn off what is not used, and leave words like "bass" out of the name, because the category says it.
- MusicRadar's list of [essential patches](https://musicradar.com/news/15-essential-synth-patches): drone, snare, hats, arp, synced lead, acid, reese, house organ, kick, fat analogue bass, pad, rave stab, sweep, strings and choir. Our bank covers all of them, plus 808, drill slides, FM bells, supersaw, lo-fi keys and hyperpop.
- The first preset decides whether there is a second one *(own judgement)*.

## Behaving well in a host

From [Steinberg's VST 3 FAQ](https://steinbergmedia.github.io/vst3_dev_portal/pages/FAQ/Processing.html):

- The block size varies from call to call, but never passes the maximum. A call may have no audio at all, only parameters.
- Sample rate and maximum block size only change while the plugin is stopped.
- State is read and set on the UI thread, also while audio runs. So nothing that state touches may lock or wait for the audio thread.
- Files, memory and windows are for other threads than the audio thread.

Also *(own judgement)*: parameter ids are for ever, values must be readable as text in the host's list, and an old or damaged state must open as something harmless.

## A picture that looks real

- [Auburn Sounds](https://www.auburnsounds.com/blog/2016-09-16_PBR-for-Audio-Software-Interfaces.html) renders its interfaces while they run, with depth, roughness and reflections. That gives small files and free scaling, but is a large job. Film strips made beforehand are simpler, but take space. We render everything beforehand at double size with the same light, and scale down once per window size.
- What makes plastic look real is not the colour but the faults *(own judgement)*: a gloss that varies with fingerprints and wiping, hairline scratches, worn edges, dirt in the seams, a soft key light and a real room in the reflections. For tape: an uneven torn end, a surface of its own (crepe, weave, film), a lifted corner and a thin shadow.
- Text is drawn by the program at the size it is shown, never in the picture. That is what keeps it sharp from 75 to 200 %.

## The name

SURR is Norwegian for a buzzing sound, for lashing something together, and for a muddle. All three fit. No synth or plugin with that name turned up in one web search. That is not a trademark search.

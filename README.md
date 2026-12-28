# SK_DAW, prototype

Kastbar prototype for en gratis, open source DAW for Windows. Den tester de største risikoene før vi bygger noe ordentlig:

1. **Patterns:** Kan ett pattern spille mange channels, gå til ulike mixer-inserts og brukes flere steder i playlist, oppå Tracktion Engine?
2. **Tegning:** Klarer JUCE en timeline med 200 spor, 5 000 klipp og 100 meters i 60 fps på Windows?
3. **VST3:** Kan vi laste en plugin, vise vinduet, og få samme lyd etter lagring og åpning?
4. **Opptak:** Havner et opptak på riktig sted etter kalibrering?
5. **Automation:** Treffer en brå endring riktig sample?

## Bygg på Windows

Du trenger Visual Studio Community med **Desktop development with C++**, og Git.

Åpne **Developer PowerShell for VS** i prosjektmappen og kjør:

```powershell
cmake --preset windows
cmake --build --preset windows-release --parallel
.\build\DawPrototype_artefacts\Release\DawPrototype.exe
```

Første bygg laster ned JUCE og Tracktion Engine og tar en stund. Senere bygg er mye raskere.

GitHub Actions bygger også `DawPrototype.exe` ved hver push. Den ligger under **Actions**, nederst på siden for hvert bygg.

## Test

- **Pattern-test (automatisk):** `.\build\PatternTest_artefacts\Release\PatternTest.exe`
- **Motortest (automatisk):** `.\build\EngineTest_artefacts\Release\EngineTest.exe` tester VST3, opptak og automation med et simulert lydkort.
- **VST3:** Trykk **Last VST3**. En instrument-plugin spiller Bass-raden, og en effekt legges på Trommer. Plugins kjører inne i appen, så en plugin som krasjer tar med seg hele appen.
- **Opptak:** Velg mikrofonen under **Lydenhet**, og trykk **Ta opp**. Bruk hodetelefoner, ellers tar mikrofonen opp beaten også.
- **Pattern-test (med ørene):** Trykk **Spill av** i appen, og endre steps mens den spiller. Endringen skal høres overalt der patternet er plassert.
- **Tegnetest:** Maksimer vinduet, åpne **Tegnetest** og trykk **Start måling**. Bruk Release-bygget. **Kopier resultat** gir en rapport du kan lime inn.
  Testen kjører fem scener med hver renderer. **Tomt vindu** er kontrollen: mister den også bilder, er det ikke tegnekoden vår som er treg. **mistet** er andelen bilder som ble bestilt, men aldri tegnet.

Kravet i tegnetesten er at 95 % av bildene kommer innen 17,7 ms: 16,7 ms for 60 fps pluss 1 ms slingring i skjermtimingen. Det er vårt eget krav, ikke en bransjestandard.

## Oppbygning

| Fil | Innhold |
|---|---|
| `src/song/Song.h` | Vår egen modell: channels, patterns, playlist. Vet ingenting om JUCE eller Tracktion |
| `src/song/SongCompiler.*` | Eneste sted som oversetter modellen til Tracktion, så motoren kan byttes |
| `src/app/` | Vinduet, pattern-siden og tegnetesten |
| `tests/PatternTest.cpp` | Sjekker hver note på sample-nivå |
| `tests/EngineTest.cpp` | Sjekker VST3, opptak og automation |
| `patches/` | Våre rettelser i JUCE og Tracktion Engine |

## Lisens

AGPL-3.0-only, se [LICENSE](LICENSE). Bruker [JUCE](https://github.com/juce-framework/JUCE) under AGPLv3 og [Tracktion Engine](https://github.com/Tracktion/tracktion_engine) under GPLv3. Trommelydene lages i koden, så ingen samples følger med.

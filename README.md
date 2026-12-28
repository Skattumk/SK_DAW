# SK_DAW, prototype

Kastbar prototype for en gratis, open source DAW for Windows. Den tester de to største risikoene før vi bygger noe ordentlig:

1. **Patterns:** Kan ett pattern spille mange channels, gå til ulike mixer-inserts og brukes flere steder i playlist, oppå Tracktion Engine?
2. **Tegning:** Klarer JUCE en timeline med 200 spor, 5 000 klipp og 100 meters i 60 fps på Windows?

VST3, opptak og automation kommer i neste steg.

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

## Lisens

AGPL-3.0-only, se [LICENSE](LICENSE). Bruker [JUCE](https://github.com/juce-framework/JUCE) under AGPLv3 og [Tracktion Engine](https://github.com/Tracktion/tracktion_engine) under GPLv3. Trommelydene lages i koden, så ingen samples følger med.

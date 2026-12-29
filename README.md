# SK_DAW

En gratis, open source DAW for Windows, bygget rundt patterns. Den er helt i starten.

## Hva som virker nå

- **Vinduer du bestemmer over:** Dra en fane for å dokke, stable eller løsne den. Løse vinduer kan ligge på en annen skjerm, og de minimeres sammen med hovedvinduet. Oppsett kan lagres med navn under **Oppsett**.
- **Kanaler:** Steps, velocity, volum, pan og valg av mixer-spor.
- **Noter:** Tegn, flytt, forleng og slett noter. Klikk på pianoet for å høre en tone.
- **Playlist:** Plasser patterns på spor, demp og solo, sett et område som gjentas.
- **Mixer:** Volum, pan, demp, solo og målere.
- **Bibliotek:** Innebygde lyder og dine egne mapper.
- Angre og gjør om, valgfri aksentfarge og størrelse.

## Hva som mangler

Du kan **ikke lagre eller åpne prosjekter** ennå, og heller ikke eksportere lyd, ta opp, legge til kanaler eller bruke effekter og VST3. Opptak og VST3 er prøvd ut i prototypen, men er ikke flyttet over.

## Snarveier

| Tast | Gjør |
|---|---|
| Mellomrom | Spill av eller pause |
| L | Bytt mellom pattern og låt |
| F5, F6, F7, F9, Alt+F8 | Vis eller skjul Playlist, Kanaler, Noter, Mixer, Bibliotek |
| Shift+mellomrom, eller dobbeltklikk på tittelen | Maksimer vinduet du peker på |
| Ctrl+Z, Ctrl+Y | Angre, gjør om |
| Ctrl mens du drar en fane | Løsne uten å dokke |
| Esc mens du drar | Avbryt |

Høyreklikk sletter noter, steps og klipp. Shift mens du drar et klipp lager en kopi. Dra øverst i linjalen i playlist for å velge hva som gjentas, og nederst for å flytte avspillingen. Ctrl+musehjul zoomer.

## Last ned

GitHub Actions bygger `SK_DAW.exe` ved hver push. Åpne **Actions**, velg det øverste bygget med grønn hake, og last ned **SK_DAW-windows** nederst på siden. Windows advarer om ukjent utgiver, fordi filen ikke er signert.

## Bygg selv

Du trenger Visual Studio Community med **Desktop development with C++**, og Git. Åpne **Developer PowerShell for VS** i prosjektmappen og kjør:

```powershell
cmake --preset windows
cmake --build --preset windows-release --parallel
.\build\SkDaw_artefacts\Release\SK_DAW.exe
```

Første bygg laster ned JUCE og Tracktion Engine og tar en stund. Alle tester: `ctest --test-dir build -C Release --output-on-failure`

## Oppbygning

| Fil | Innhold |
|---|---|
| `src/song/Song.h` | Vår egen modell: channels, patterns, playlist, mixer. Vet ingenting om JUCE eller Tracktion |
| `src/song/SongCompiler.*` | Eneste sted som oversetter modellen til Tracktion, så motoren kan byttes |
| `src/dock/` | Modellen for vindusoppsettet, også uten JUCE |
| `src/ui/` | Appen: vinduer, paneler og utseende |
| `src/app/` | Prototypen fra fase 0: tegnetest, opptak og VST3 |
| `tests/` | `PatternTest`, `EngineTest`, `SessionTest`, `DockTest` og `UiTest` |
| `patches/` | Våre rettelser i JUCE og Tracktion Engine |
| `docs/DESIGN.md` | Reglene for utseende og vinduer |

## Prototypen

`DawPrototype.exe` ligger i samme bygg. Den tester det vi var mest usikre på: opptak, VST3 og om tegningen er rask nok. I tegnetesten skal 95 % av bildene komme innen 17,7 ms. Det er vårt eget krav, ikke en bransjestandard.

## Lisens

AGPL-3.0-only, se [LICENSE](LICENSE). Bruker [JUCE](https://github.com/juce-framework/JUCE) under AGPLv3 og [Tracktion Engine](https://github.com/Tracktion/tracktion_engine) under GPLv3. Alle innebygde lyder lages i koden, så ingen samples følger med.

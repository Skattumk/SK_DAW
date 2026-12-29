# SK_DAW

En gratis, open source DAW for Windows, bygget rundt patterns. Den er i en tidlig fase, så ta kopier av det du er glad i.

## Hva som virker nå

- **Prosjekter:** Nytt, åpne, nylige, lagre, ny versjon og sikkerhetskopier. Etter et krasj tilbyr appen en kopi av det du ikke rakk å lagre.
- **Kanaler:** Steps, velocity, volum, pan, demp, solo og valg av mixer-spor. Legg til innebygde lyder, egne lydfiler eller VST3-instrumenter. Et instrument får sitt eget mixer-spor.
- **Noter:** Tegn, mal, del, lim, demp, kopier og flytt noter. Klikk på pianoet for å høre en tone.
- **Playlist:** Plasser patterns på spor, og dra inn lydfiler fra biblioteket eller Utforsker. Klipp kan forkortes i kantene, deles, kopieres og dempes. Dobbeltklikk på et klipp for å redigere det, og på et spornavn for å endre det.
- **Spill og ta opp noter:** Bruk et MIDI-keyboard, eller PC-tastaturet med **Ctrl+T**. I pattern-modus legger hver runde til mer.
- **Ta opp lyd:** Fra mikrofon eller lydkort, rett inn i playlisten på et eget mixer-spor. Trykk **R**, velg **Lyd**, og start.
- **Mixer:** Volum, pan, målere og en effektkjede per spor og på master.
- **Effekter:** EQ, kompressor, klang, ekko, lavpass, høypass, chorus og phaser, og dine egne VST3-effekter.
- **Eksport:** WAV i 16, 24 eller 32 bit, av låten eller ett pattern, også som en loop uten skjøt.
- **Vinduer du bestemmer over:** Dra en fane for å dokke, stable eller løsne den. Oppsett kan lagres med navn.

## Hva som mangler

- **Automation.** Den er prøvd ut i prototypen, men er ikke flyttet over.
- Lyd kan ikke strekkes, så en loop i et annet tempo passer ikke. Du kan heller ikke høre deg selv gjennom mixeren mens du tar opp, eller måle forsinkelsen i lydkortet. Ligger et opptak litt feil, dra det med Alt.
- De tre innebygde synthene har fast lyd, og samples kan ikke klippes eller stemmes.
- Limiter, sends og sidechain. Ekko stilles i millisekunder, ikke i steps.
- Swing, tempoendringer, andre taktarter enn 4/4, MIDI-import og eksport av hvert spor for seg.
- VST2-plugins (`.dll`) støttes ikke.

Middels C heter C5, som i FL Studio.

## VST3-plugins

1. Installer pluginen som vanlig. De fleste havner i `C:\Program Files\Common Files\VST3`.
2. Velg **Valg > Søk etter VST3-plugins**. Ligger dine et annet sted, legg til mappen under **Valg > Mapper med plugins** først.
3. Legg til instrumenter med **Legg til kanal**, og effekter med **Legg til effekt** i mixeren.

Søket prøver hver plugin i en egen prosess, så en som krasjer ikke tar med seg appen. Når pluginen først er i bruk, kjører den i samme prosess som SK_DAW, og da kan et krasj ta med seg alt.

## Hurtigtaster

De følger FL Studio der det samme finnes her. **F1** viser hele listen.

| Tast | Gjør |
|---|---|
| Ctrl+O, Ctrl+S, Ctrl+N, Ctrl+R | Åpne, lagre, lagre ny versjon, eksporter |
| Mellomrom, Ctrl+mellomrom, L | Start og stopp, start og pause, bytt mellom pattern og låt |
| F5, F6, F7, F9, Alt+F8 | Playlist, Kanaler, Noter, Mixer, Bibliotek |
| 1 til 9, + og -, F4 | Velg pattern, neste og forrige, neste tomme |
| P, B, D, T, E, C | Tegn, mal, slett, demp, marker, del |
| R, Ctrl+M, Ctrl+T | Ta opp, metronom, spill på PC-tastaturet |
| Ctrl+dra, Shift+dra, høyreklikk | Marker, dra en kopi, slett |
| Ctrl+B, Ctrl+U | Gjenta det som er markert, gjør klipp uavhengige av de andre |
| Shift+Q, Ctrl+G | Fest til rutenettet, lim sammen noter |

## Ta opp lyd

- Bruk hodetelefoner, ellers tar mikrofonen også opp låten og metronomen.
- Filene legges i mappen `Opptak` ved siden av prosjektet. Er prosjektet ikke lagret ennå, havner de i `Dokumenter\SK_DAW\Opptak`.
- Høyreklikk på opptaksknappen for å velge mikrofon, kanal og inntelling.
- Det som ble tatt opp under inntellingen, ligger skjult foran klippet. Dra i venstre kant for å få den fram.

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
| `src/song/SongEdits.*`, `SongFile.*` | Endringer i en låt, og filformatet. Også uten JUCE |
| `src/song/SongCompiler.*` | Eneste sted som oversetter modellen til Tracktion, så motoren kan byttes |
| `src/dock/` | Modellen for vindusoppsettet, også uten JUCE |
| `src/ui/` | Appen: vinduer, paneler, prosjekter, plugins og utseende |
| `src/app/` | Prototypen fra fase 0: tegnetest, opptak og VST3 |
| `tests/` | Testene. `CLAUDE.md` sier hva hver av dem sjekker |
| `assets/` | Skrifttypen, med kilde og lisens |
| `patches/` | Våre rettelser i JUCE og Tracktion Engine |
| `docs/DESIGN.md` | Reglene for utseende og vinduer |

## Prototypen

`DawPrototype.exe` ligger i samme bygg. Den tester det vi var mest usikre på: opptak, VST3 og om tegningen er rask nok. I tegnetesten skal 95 % av bildene komme innen 17,7 ms. Det er vårt eget krav, ikke en bransjestandard.

## Lisens

AGPL-3.0-only, se [LICENSE](LICENSE). Bruker [JUCE](https://github.com/juce-framework/JUCE) under AGPLv3 og [Tracktion Engine](https://github.com/Tracktion/tracktion_engine) under GPLv3. Alle innebygde lyder lages i koden, så ingen samples følger med. Skrifttypen er [Geist](https://github.com/vercel/geist-font), under [SIL Open Font License 1.1](assets/fonts/OFL.txt).

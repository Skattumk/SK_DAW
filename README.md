# SK_DAW

En gratis, open source DAW for Windows, bygget rundt patterns. Den er i en tidlig fase, så ta kopier av det du er glad i.

## Hva som virker nå

- **Prosjekter:** Nytt, åpne, nylige, lagre, ny versjon og sikkerhetskopier. Etter et krasj tilbyr appen en kopi av det du ikke rakk å lagre.
- **Kanaler:** Steps, velocity, volum, pan, demp, solo og valg av mixer-spor. Legg til innebygde lyder, egne lydfiler eller VST3-instrumenter. Et instrument får sitt eget mixer-spor.
- **Noter:** Tegn, mal, del, lim, demp, kopier og flytt noter. Klikk på pianoet for å høre en tone.
- **Playlist:** Plasser patterns på spor, og dra inn lydfiler fra biblioteket eller Utforsker. Klipp kan forkortes i kantene, deles, kopieres og dempes. Dobbeltklikk på et klipp for å redigere det, og på et spornavn for å endre det.
- **Spill og ta opp noter:** Bruk et MIDI-keyboard, eller PC-tastaturet med **Ctrl+T**. I pattern-modus legger hver runde til mer. Pedalen gjør tonene lengre. Pitch bend og mod-hjul blir med i opptaket, og bytter bare ut den delen av en gammel kurve som du spiller over. De kan også tegnes under notene: klikk på **Velocity** til venstre for å bytte. Mod-hjulet åpner filteret i Bass, Keys og Lead, og i SURR bestemmer lyden hva det gjør. Lydfiler på en kanal følger ikke hjulene.
- **Automation:** Høyreklikk på en knott eller fader og velg **Lag automation-klipp**. Klippet legges i playlisten, og kurven redigeres i et eget vindu. Høyreklikk på et punkt for å holde verdien til neste punkt, som en trapp. Ligger to klipp for samme knott oppå hverandre, gjelder det som startet sist. For VST3-plugins ligger valget i menyen til pluginen, med knotten du rørte sist øverst. Knotter og fadere beveger seg mens låten spiller.
- **Ta opp lyd:** Fra mikrofon eller lydkort, rett inn i playlisten på et eget mixer-spor. Trykk **R**, velg **Lyd**, og start.
- **Lyd som følger tempoet:** En loop med tempoet i filen eller navnet (som `Trommer 128 BPM.wav`) passer med en gang, og tonehøyden er den samme. Trommeslagene kopieres som de er, så de ikke blir bløte. Andre lyder følger tempoet når du velger det under **Tempo og lengde** i menyen på klippet. Der kan du også strekke det til et antall takter. Opptak følger tempoet fra du tar dem opp. Når du endrer tempoet, har lyden feil tonehøyde til den er strukket. Det står **strekkes …** på klippet så lenge, hvis det er bredt nok.
- **SURR:** Vår egen synth, et leketøy som ble reparert med teip. 64 presets, FM, ringmodulasjon og alt under lokket. Finnes både i appen og som en VST3 du kan bruke i andre programmer.
- **Mixer:** Volum, pan, målere og en effektkjede per spor og på master.
- **Effekter:** EQ, kompressor, klang, ekko, lavpass, høypass, chorus og phaser, og dine egne VST3-effekter.
- **Eksport:** WAV i 16, 24 eller 32 bit, av låten eller ett pattern, også som en loop uten skjøt.
- **Vinduer du bestemmer over:** Dra en fane for å dokke, stable eller løsne den. Oppsett kan lagres med navn.

## Hva som mangler

- Chorus, phaser og tiden i ekkoet kan ikke automatiseres. Det kan heller ikke tempoet, demping, effekter av og på, og volum og pan for et lydklipp. Du kan heller ikke ta opp at du skrur på en knott.
- Appen finner ikke tempoet i en lyd ved å lytte. Står det verken i filen eller navnet, må du skrive det inn eller strekke klippet til riktig antall takter. Du kan heller ikke høre deg selv gjennom mixeren mens du tar opp, eller måle forsinkelsen i lydkortet. Ligger et opptak litt feil, dra det med Alt.
- De tre enkle synthene (Bass, Keys og Lead) har fast lyd, og samples kan ikke klippes eller stemmes.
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
- Et nytt forsøk fra samme sted demper det forrige, så du bare hører det siste. Knappen står på til du trykker **R** igjen.
- Filene legges i mappen `Opptak` ved siden av prosjektet. Er prosjektet ikke lagret ennå, havner de i `Dokumenter\SK_DAW\Opptak`.
- Høyreklikk på opptaksknappen for å velge mikrofon, kanal, mixer-spor og inntelling.
- Det som ble tatt opp under inntellingen, ligger skjult foran klippet. Dra i venstre kant for å få det fram. Starter klippet på takt 1, må du flytte det til høyre først.

## Last ned

GitHub Actions bygger `SK_DAW.exe` ved hver push. Åpne **Actions**, velg det øverste bygget med grønn hake, og last ned **SK_DAW-windows** nederst på siden. Samme sted ligger **SURR-windows-vst3**. Pakk ut mappen `SURR.vst3` i `C:\Program Files\Common Files\VST3` for å bruke synthen i for eksempel FL Studio. Windows advarer om ukjent utgiver, fordi filen ikke er signert.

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
| `synth/` | SURR, synthen, med sine egne tester og sin egen README |
| `tests/` | Testene. `CLAUDE.md` sier hva hver av dem sjekker |
| `assets/` | Skrifttypen, med kilde og lisens |
| `patches/` | Våre rettelser i JUCE og Tracktion Engine |
| `docs/DESIGN.md` | Reglene for utseende og vinduer |

## Lisens

AGPL-3.0-only, se [LICENSE](LICENSE). Bruker [JUCE](https://github.com/juce-framework/JUCE) under AGPLv3 og [Tracktion Engine](https://github.com/Tracktion/tracktion_engine) under GPLv3. Alle innebygde lyder lages i koden, så ingen samples følger med. Lyd strekkes med [Signalsmith Stretch](https://github.com/Signalsmith-Audio/signalsmith-stretch) (MIT), som følger med Tracktion Engine. Skrifttypen er [Geist](https://github.com/vercel/geist-font), under [SIL Open Font License 1.1](assets/fonts/OFL.txt). SURR bruker [Caveat Brush](https://github.com/google/fonts/tree/main/ofl/caveatbrush) under [samme lisens](synth/assets/fonts/CaveatBrush-OFL.txt), og bildene i den er laget med CC0-teksturer, se [synth/assets/README.md](synth/assets/README.md).

# Design

How SK_DAW looks, and why. `src/ui/Theme.*` holds the values. Change them there, never in a panel.

## Three materials

| Material | Used for | Look |
|---|---|---|
| Panel | Everything that holds something else | Flat satin grey, edge to edge, a dark line between panels |
| Display | Things you read: playlist, notes, meters, position, lists | Sunk dark glass |
| Raised | Things you grab: keys, knobs, faders, steps, clips, notes | A little light on top, a small shadow below |

If it cannot be grabbed, it is not raised. Light always comes from above. No grain, knurling, screws or brushed metal.

## Colour

- One accent. It means "on, chosen or playing now", and nothing else. The user picks it, so never write a fixed orange. The arc of a knob is grey until the knob is touched, or belongs to the selected channel or track. Among tabs, only the panel that gets the shortcuts has an accent line.
- Red is only for recording and clipping. Meters turn amber above −6 dB.
- Clip and pattern colours come from `theme::tone()`: a dark body with light contents, all equally strong.
- Clip contents are quieter than clip names.
- Text needs a contrast of at least 4.5:1, and is never smaller than 12 px (11 px on piano keys).

## Type

Geist, regular and semibold, comes with the app. Digits have the same width, so that a number stands still while it changes.

## Shapes

- Panels have square corners. Controls have a radius of 3 to 5 px.
- Icons are our own: one colour, a 20 px grid, 1.5 px round strokes. Do not copy icons from other programs.
- What looks raised can be clicked, and what can be clicked looks raised or lights up under the mouse.
- A knob or fader that automation turns moves while the song plays, and goes back to the user's own position when it stops. The dot shows which ones.
- A step is on or off. Its velocity is shown only while the Velocity button is on.

## Windows

- Every panel can be docked, stacked as a tab, floated or closed. `dock::Layout` decides where things are, and `ui::DockManager` only shows it.
- Dragging a **tab** docks. Dragging the **empty part of the header** of a floating window only moves it. Ctrl prevents docking, and Esc cancels.
- A floating window belongs to the main one: it stays above it, is minimised with it, and has no button of its own on the taskbar. It keeps its place when the main window moves.
- Closing remembers the place until the app is closed, so opening again puts the panel back where it was.
- A panel must work in any size. When it gets small, drop the least important controls first; never let them overlap.
- Do not stop the user with a dialog for a name or a value. Use `actions::askForName()`.
- Show no button that does nothing. A feature that is missing is simply not there yet.

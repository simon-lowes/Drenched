# Moving a mic group at a captured spot (held from release)

**Status: built, switched off in every build, betas included, until a patent attorney has looked at it.**

Internal triage (not legal advice): `legal/fto-triage-listener-move-2026-12-12.md` in the
project files; brief for an attorney: https://claude.ai/artifact/2gvcHjgJokeBngFVAo7gaZ.

In the rooms with spot mics (a recorded room with its B-format capture), every mic
stands at the captured spot: a mic group's **Across** and **Along** are greyed and only
**Turn** is heard. This feature lets a group in a lane move up to 1.5 m from the spot.

## Why it is held

A patent (atmoky, WO2021237265A1 / EP4158911) covers moving the listener in a measured
multichannel room response by finding its salient reflections, locating them, and
re-gaining, turning and delaying each for the new place. S chose on 2026-12-12 to build a
design-around and hold it until counsel has looked at it. There is no counsel yet, so on
the same day S chose to remove the one borderline step (below) and keep it switched off
until a patent attorney has looked at it.

## How it works (the design-around)

`modelSpotTwin()` (engine, `ImpulseResponseSynth.cpp`) builds the room's *modelled twin*:
a shoebox of the recorded room's estimated size with its measured decay, the spot where
the main pair stands, and every mic of the rig at the spot. It renders the moving lane's
**early sound only** (direct sound and image-source reflections) twice, at the spot and
moved. `shapeSpotMics()` (`RecordedResponse.cpp`) then:

- replaces the lane's early sound with the twin's moved one, crossfading back to the
  recording between the twin's mixing time and twice it, so the recorded tail plays on;
- sets the twin's level from the energy of the recording's early window at the spot (one
  number for the lane), so the lane keeps its level at the spot and grows or fades as the
  move takes it nearer to or further from the stage;
- hands over in time only: however short the move, the twin's early sound replaces the
  recording's whole, and the recording comes back only after the mixing time, the same
  at every distance. Nothing in the recording's early window is turned down or up for
  the new place. (Until 2026-12-12 the twin was eased in over the first 25 cm by turning
  the recording's early window down; the internal patent triage flagged that as the one
  borderline step, so it was removed.) A small move therefore changes the early sound at
  once rather than gradually; the 40 ms kernel crossfade keeps that change click-free.

Nothing is taken from the recording's reflections: no peak is found, located, re-gained,
turned or delayed, and no part of its early sound is re-gained for the new place. The recording supplies the twin's size, its decay and one energy
figure; everything else in the early sound is modelled.

## The switch

- CMake `DRENCHED_LISTENER_MOVE` (default **OFF**) defines `DRENCHED_LISTENER_MOVE` for the
  plugin. `DrenchedProcessor::movesAtSpot()` reads it and sets
  `ImpulseResponseRequest::movesAtSpot`; the interface gets `spotMoves` and opens Across
  and Along at a spot.
- Off, the engine never calls the twin and sessions play exactly as before (tested by
  `[spotmove]` in the engine tests and `[move]` in the plugin tests).
- No CI workflow or beta build sets it. Do not turn it on for a beta or release until
  a patent attorney has said yes.

## When a patent attorney clears it

1. Turn the option on by default (or remove it) and drop the `if` in the plugin test.
2. Replace the guide's sentence "In a room with **Spot mics** the mics can't leave the
   spot, so only **turn** is heard there and Across and Along are greyed." with: "In a
   room with **Spot mics** a group moves up to 1.5 m from the spot; its early sound then
   comes from a model of the room, and the recording plays on after it." Regenerate the
   HTML with `tools/user_guide_html.sh`.

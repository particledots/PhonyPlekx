# Phony Plekx

An original AU / VST3 audio effect for Logic Pro: a stereo space that moves without a break between a reverb and a multi-tap
echo, inspired by the Make Noise soundhack Plexiphon. It is not a copy, contains no Make Noise or soundhack artwork or code,
and is not affiliated with either. The module's code is closed and its method is not published; its manual and product page
were used only to understand what the controls do. It is not meant to sound identical.

In Logic: **Audio Units > particledots > Phony Plekx** (an audio effect: put it in an Audio FX slot, mono, mono to stereo, or
stereo).

Status: **finished. 0.1.0 (milestone 1 of 1) tested in Logic on Apple Silicon and Intel on 2026-12-31: works.**

## Installing

Unzip the `PhonyPlekx-macOS` package and double-click `Install-Unofficial-Plugin.command` (it asks for your Mac password once
and installs the AU). `INSTALL.txt` in the package has the manual steps too. Universal binary (Apple Silicon and Intel),
macOS 11 or newer, ad-hoc signed.

## What it does

```
track ─► Level ─┬─► Send (button, pattern) ─► the network ─┐
                │                                          ├─► Mix ─► Out ─► limiter ─► out
                └────────────────── dry ───────────────────┘
```

The network is eight feedback paths a side whose outputs are tangled together and fed back. Plexus untangles them one by one.

| Control | What it does |
|---|---|
| Level | How loud the sound goes in, dry sound included. 0 dB at 2:30, +12 dB at full. |
| Plexus | Left: eight paths, fully tangled, a reverb. Turning right they leave one by one. Right: one path with two extra taps, a multi-tap echo. |
| Size | The longest path: 18 to 300 ms at the reverb end, 40 ms to 2 s at the echo end, where it is the repeat. Moving it bends the pitch like tape. |
| Sync | Size in notes of Logic's tempo, 1/32 to 1 bar. Exact from Plexus 80% up. One longer than 2 s falls back to the longest that fits. |
| Diffuse | Sharp on the left; to the right softer, with early reflections, and every repeat smears more. |
| Decay | How long it rings. The mark is **endless**; above it, **beyond**: the sound grows to a fixed level and holds there. |
| Color | Neutral at the mark (1:00). Left: darker and darker over time. Right: brighter and brighter. |
| Couple | Left: two separate networks (dual mono). Right: fully linked, every repeat changes sides. |
| Skew | Off; **Opposite**: the amounts spread left and right, and movement pulls them apart; **Together**: the spread stays, both sides move the same way. Clear sets the three amounts to 0. |
| Send | Lets the sound into the network or not. The tail and the dry sound carry on. |
| Send Pattern | 16 steps, locked to the song while Logic plays. A lit step lets the sound in. Drag across steps to set several. |
| Move and its menu (under seven controls) | Moves the control from LFO 1, LFO 2 or the Follower, up to its whole travel. |
| LFO 1, LFO 2 | 0.01 to 20 Hz, or 8 bars to 1/32 with Sync. Seven shapes; the random ones are the same on every bounce. |
| Follower | Reads how loud the output is. |
| Mix | Dry and network, both at full in the middle. |
| Out | Output level. The last limiter is always on: untouched below -3 dB, never above -0.2 dB. |
| Zoom | Window size 75% to 200% (saved with the project). |

No latency.

### Factory presets

In Logic's preset menu and on the panel. All except First Load are level matched: averaged over pink noise, a drum loop and a
bass line they come out as loud as the dry sound, within 1 dB (checked on every build).

First Load, Small Room, Bright Plate, Long Hall, Metal Tank, Neither Nor, Scattered Steps, On the Grid, Side to Side, Dub
Send, Loud Is Short, Room to Echo, Two Places, Endless Wash.

## The panel

The gold "sections" look of the particledots plugins: colours, fonts and drawing helpers copied unchanged from Anamnesis
0.3.1's `Style.h` under this plugin's own namespace. 1000 x 676 units at 100%.

- **Echo shape now**: one click sent through a second copy of the same network with the settings of this moment, and the
  energy that comes out. Left upwards, right downwards, 54 dB high, 2, 4 or 8 seconds long.
- **Size now**: each side's longest path, and the length of all eight: tall while tangled, short once it has left.
- Both follow the movement while Logic plays, and the knobs while it is stopped.
- The gold lines are the true signal path. A control that does nothing at the moment is dimmed.
- The fixed artwork is drawn once into a stored picture. Nothing is drawn while the window is closed.

## From the module to the plugin

| Module | Plugin |
|---|---|
| Level, Mix, Couple, Plexus, Size, Diffuse, Decay, Color | the same |
| CV inputs and their amount knobs | Move and its menu |
| CV Out | the Follower |
| Send gate | Send and its pattern |
| Skew button (yellow, green, held) | Skew Opposite, Together, Clear |
| Size window | Size now and Echo shape now |

**Confirmed by the manual**: what each control does, Level's 0 dB at about 2:30, Color's neutral at 1:00, Plexus up meaning
fewer and less tangled paths, Size as room size or repeat rate, Diffuse as filtering and early reflections, Decay beyond
infinite, Couple fully left as dual mono and having a say in the times, Skew's two directions with the amount kept, Send not
changing the mix, and the envelope of the output.

**This version's choices, not the module's**: the network itself (eight paths, how they are tangled and how they leave), every
time and range, the echo end's taps (1/2 and 3/4 of the repeat on the left, 3/8 and 5/8 on the right), the filters behind
Color and Diffuse, Couple's two halves (up to 12:00 it also spreads the times), how endless is held, Skew's amounts on knobs of
their own, Size's Sync, the Send pattern, everything under Movement, the Mix law, Out, the limiters, the presets.

Pitch Snap and the scales are not included: nothing here plays notes.

## Controls and codes

All 55 controls were fixed in 0.1.0 (ids, order, ranges, menus), so automation and saved projects never break. They are listed
in `check/golden/layout-0.1.0.txt`, which every build checks. Anything new is added at the end.

AU type `aufx`, plugin code `Phpx` (used by no other particledots plugin), manufacturer `Pdot`, bundle id
`com.particledots.phonyplekx`, internal name `PhonyPlekx`.

## Later (ideas, not built unless asked)

- A Clear button for the tail.
- The Follower reading the input, or a side chain.
- More patterns for the echo end's taps.

## How it is built and checked

GitHub Actions builds everything; nothing is compiled on a Mac by hand. Every push runs:

1. **Engine self-test** (`engine/tests`, plain C++; on Linux and on the Mac runner): echo times at 44.1 to 192 kHz; decay
   times against the read-out; the top of Decay for a minute (the level holds and no whistle builds up); two minutes of
   full-scale noise at +24 dB; Color over time; Couple, including that no repeat is lost in mono; Skew; the Send pattern;
   every Move; every control swept, swept fast and thrown from end to end without clicks; loudness while Plexus and Size
   sweep; two bounces identical; random automation of everything at seven sample rates; the echo picture against the real
   sound; the first-load sound; the presets' levels. **CPU, with a hard limit: the heaviest setting under 8% of one core at
   48 kHz.**
2. **Plugin-layer check** (`check/`, `PhonyPlekxCheck`): the control list, saved projects, hosting like Logic, tempo and bar,
   the panel at five zoom sizes (every text, every value and menu entry, no overlaps, dimming, what it shows against what the
   engine does, the drawing cost), the presets, heavy automation, every read-out. It also draws the `panel-pictures` download.
3. **macOS build**: AU and VST3, universal, ad-hoc signed; Apple's **auval** (Apple Silicon and Intel) and **pluginval**
   (strictness 5, AU and VST3). Any failure makes the build red. Then the package with the shared installer and INSTALL.txt.

Layout: `engine/` (the sound: plain C++17, no JUCE, reusable), `plugin/` (the AU / VST3 wrapper, controls, panel), `check/`,
`tools/install/` (the shared installer, unchanged).

## Reused code (all from particledots repos)

- **Disperson Delayed**: the repo layout, workflow, check program, README and CHANGELOG style, preset system with level
  matching, the LFO shapes and tempo lengths, the follower, the knobs, switches and menus.
- **Anamnesis**: `Style.h`, the fonts, the stored-artwork drawing, the installer.
- **Mimic-Phon**: the soft limiter in every feedback path (with a lower knee), and Skew's idea that the spread stays when both
  sides move together again. Its Color and Halo were not used: Color there is neutral at 3:00 and works once per echo, which
  would darken a dense reverb far too fast.
- **New**: the network, its endless hold, Color, Diffuse, Couple, the Send pattern, the echo picture, the safety limiter, the
  presets and the panel layout.

Fonts: Space Grotesk and Marcellus (SIL Open Font License, licences in `plugin/Fonts/`), both built into the plugin.

## Test results

**Milestone 1 (0.1.0), 2026-12-31: works.** Tested by Bryn in one round ("All sounds wonderful"), commit 2c01f21, Actions run
53071296316 (all jobs green; auval passed as Apple Silicon and as Intel code; pluginval strictness 5 passed for AU and VST3).

- **Apple Silicon** ("M4/5"; the M4 Mac mini runs macOS Tahoe and Logic Pro 11.2.2), all eight steps passed with no issues:
  installing and first load; Plexus and Size swept from end to end; Color from end to end; Endless Wash holding, then dying away
  with Decay; On the Grid staying on the beat through a tempo change; Dub Send and its steps; all 14 presets; Zoom 75% and 200%,
  with settings and zoom coming back after saving and reopening the project.
- **Intel Mac** (macOS 12.7.8, Logic Pro 10.7.8): no overload messages, and no problem reported. Its steps were installing and
  first load, the Plexus and Size sweeps, Endless Wash, and zoom with saving and reopening.

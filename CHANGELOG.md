# Changelog

## 0.1.0 — milestone 1 of 1

- Tested in Logic by Bryn on 2026-12-31, commit 2c01f21, Actions run 53071296316, all in one round: works. Apple Silicon
  ("M4/5"): all eight test steps, no issues. Intel Mac: no overload messages, no problem reported.
- First build. AU (`aufx` / `Phpx` / `Pdot`) and VST3, universal binary (Apple Silicon and Intel), macOS 11 or newer, ad-hoc
  signed. In Logic: Audio Units > particledots > Phony Plekx.
- The network: eight feedback paths a side, from a fully tangled reverb to a multi-tap echo with Plexus, without a break or a
  cross-fade. Size, Diffuse, Decay (to endless and beyond), Color, Couple.
- Changed after the approved sound samples: at the echo end Couple no longer turns some repeats upside down on one side (they
  cancelled each other on a mono track; the third echo vanished).
- Skew (Off, Opposite, Together, three amounts, Clear), Send with a 16-step pattern on Logic's beat, Size Sync, Level, Mix, Out
  and a safety limiter that is always on.
- Movement for seven controls: two LFOs with tempo sync and a follower of the output.
- 14 presets, level matched.
- The complete control list (55 controls), stored in `check/golden/layout-0.1.0.txt`.
- The panel as approved (draft 1, 2026-12-31), 1000 x 676 units, Zoom 75% to 200%.

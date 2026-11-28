# EXP-001 — DSP neutrality research

**Branch:** `exp/001-dsp-neutrality` · **Status:** in progress (measurements, no production change)
**Task:** see `AI_COLLABORATION/TASK.md` (problems A, B, delay transitions).

## Reproduce

```
cmake -S . -B build
cmake --build build --config Release --target MoonPhaseResearch
build/MoonPhaseResearch_artefacts/Release/MoonPhaseResearch AI_COLLABORATION/EXPERIMENTS/EXP-001_dsp-neutrality/results
```

Runs offline in ~20 s, deterministic (fixed seeds). Prints `R:` lines (summary) and writes:

| file | content |
|---|---|
| `results/A4_fractional.csv` | fractional-delay accuracy: original vs solutions A, B, A+B |
| `results/B_stages.csv` | amplitude, phase, group delay of every band-path stage at 30 Hz … 10 kHz |
| `results/B_dense.csv`, `B_phase.svg`, `B_groupdelay.svg` | dense curves of the band path at angle 0 |
| `results/C_midfade.csv`, `C_midfade.svg` | level at the middle of an x ↔ band-path crossfade, per frequency and fade law |
| `results/D3_fir.csv` | linear-phase FIR rotator prototype: latency, angle error, magnitude, pre-ringing |
| `results_win.txt` | full printout, Windows x86-64 (MSVC) |

## Code

| file | what |
|---|---|
| `ResearchMain.cpp` | the measurements (sections A–E) |
| `FdlProto.h` | copy of the FractionalDelayLine interpolator with solution A / B switchable; verified bit-identical to production (A0) |
| `ResearchCommon.h` | double FFT, DTFT, unwrap, group delay, SVG/CSV helpers |

Production classes used read-only: `Crossover6`, `HilbertPair`, `StereoCorrector`, `FractionalDelayLine`.

## Not done yet

- runs on macOS arm64 / x86-64 (only Windows so far)
- C on real signals (sweep, impulse, noise, music) through the plugin, level over time
- D4 (STFT) prototype, CPU measurement of D3
- E on music and noise; hybrid C prototype

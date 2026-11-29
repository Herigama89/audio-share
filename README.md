# Multi Master Comp

Multiband + master bus compressor (AU / VST3 / Standalone) built with JUCE 8.
Every band and the master section run a model of the UADx SSL G Bus Compressor,
measured from 13 bounces made in Logic (see `tests/MultiMasterComp_SSL_model.json`).

## Build on your Mac

You need Xcode's command line tools and CMake (the same ones you use for Audio Tech Pro):

```
xcode-select --install
brew install cmake ninja
```

Then, from this folder:

```
cmake -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build --target MultiMasterComp_AU MultiMasterComp_VST3 MultiMasterComp_Standalone
```

The first run downloads JUCE 8.0.4 from GitHub (needs internet). To use a JUCE copy you
already have, add `-DJUCE_DIR=/path/to/JUCE`.

The build copies the plugins to:

- `~/Library/Audio/Plug-Ins/Components/Multi Master Comp.component` (Logic uses this one)
- `~/Library/Audio/Plug-Ins/VST3/Multi Master Comp.vst3`

Open Logic. It checks new Audio Units on launch; the plugin appears under
**Audio Units > Audio Tech > Multi Master Comp**. If Logic skips it, run
`auval -v aufx Mmcp Atch` in Terminal and restart Logic.

### Optional: the Orbitron font for the VU numbers and title

Download **Orbitron** from Google Fonts (SIL Open Font License) and copy
`Orbitron-Bold.ttf` (or the variable font .ttf) into `Resources/`, then rebuild.
Without it the plugin uses a bold system font.

## What is inside

| Part | File |
|---|---|
| SSL G model (measured tables, attack/release, auto release, SC filter) | `Source/SSLData.h`, `Source/SSLComp.h` |
| 1–8 band Linkwitz-Riley 24 dB/oct splitter (sums flat) | `Source/Crossover.h` |
| MultiMeter: LUFS (BS.1770), true peak, correlation | `Source/Meters.h` |
| Parameters, audio chain, state | `Source/PluginProcessor.*` |
| UI: rack images, neon knobs, GR VU, band display | `Source/PluginEditor.*` |

### Signal flow

input → band splitter → per-band SSL compressor (threshold, ratio, attack, release, mix,
makeup, solo, bypass) → sum → master SSL bus compressor (threshold, ratio 2/4/10, attack,
release incl. Auto, makeup, SC high-pass, mix) → output gain.

DYN EQ turns the whole multiband section on and off. The master keeps working either way.

### UI notes

- The window is resizable from the corner, keeps its shape, and reopens at the size you left it.
  The size is saved with the session.
- Master knobs: drag up/down or scroll, double-click to reset.
- Band display: double-click to add a band (up to 8), drag a line to move a crossover, drag a
  dot to set that band's threshold (LINK moves all bands together). Click a band to select it.
- METER switches the VU between master gain reduction and the selected band.
- The band's release knob at its top end is AUTO (the SSL auto release).
- The band "KNEE" knob from the mockup is **MIX** (parallel compression per band): the SSL
  has no knee control, its knee is part of the measured curve.

## Accuracy check (no JUCE needed)

```
cmake --build build --target mmc_test_ssl
./build/mmc_test_ssl "<folder with the T01..T13 bounces>" SSL_TestSignal_48k.wav
```

This runs the engine on the test tone with each SSL setting and compares it to the UADx bounce
in 10 ms windows. Measured average differences: 0.08–0.26 dB for ratio, threshold, makeup,
attack 1–3 ms and every release setting; 0.41 dB at attack 0.1 ms (one window at the start click,
otherwise under 0.41 dB); 0.47 dB with the SC filter; 0.57 dB at attack 30 ms.

Not measured yet (interpolated between measured steps): attack 0.3 and 10 ms, release 0.6 s,
and ratio 10:1 above its first 4 dB of gain reduction.

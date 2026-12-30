# Building the Windows VST3

Notes for carrying on from the Mac (written 30 December 2026). The current work is on the `feat/decoded-dsp` branch, not `main`.

To have Claude Code do it, open the project folder on the PC and say:

> Read PC-HANDOFF.md, then build and install the Windows VST3.

## Steps

You need Git and Visual Studio with the "Desktop development with C++" workload (it includes CMake).

1. Get the branch:

   ```
   git clone https://github.com/Christopher68s/AeroVerb-SFX90-SPX90-Emulation.git
   cd AeroVerb-SFX90-SPX90-Emulation
   git switch feat/decoded-dsp
   ```

   If the folder is already there: `git fetch`, `git switch feat/decoded-dsp`, `git pull`.

2. Get JUCE, which is not stored in this repository (if a `JUCE` folder is there from before 30 December 2026, delete it first: it has an older VST3 toolkit):

   ```
   git clone --depth 1 --branch 8.0.18-security https://github.com/juce-framework/JUCE.git JUCE
   ```

3. In a "Developer Command Prompt for VS":

   ```
   cmake -B build -DCMAKE_BUILD_TYPE=Release
   cmake --build build --config Release --parallel
   build\Release\AeroFX90_Tests.exe
   ```

   All 49 tests passed on the Mac.

4. Copy `build\AeroFX90_artefacts\Release\VST3\DSX90.vst3` to `%LOCALAPPDATA%\Programs\Common\VST3\`, then rescan in the DAW.

`Build_and_Install_DSX90.bat` only rebuilds an already configured `build` folder, and expects one particular Visual Studio path. Use the steps above the first time.

## State of things

- Mac AU, VST3 and standalone: built and installed; the VST3 loads in Cubase 13 (an earlier version of this branch).
- iPad (AUv3 and standalone): builds for the simulator. Not yet seen running, and not tried on a real iPad. It can only be built on a Mac.
- Windows: not yet built from this branch.

## Still to check by ear or by hand

- REVERB & GATE trigger level: the response curve is an estimate.
- RECALL (press, choose with the arrows, press again), BALANCE (twice for output level), UTILITY (names programs in memories 31-90).
- Possible differences from the original, possibly SPX90 II features: extra EQ controls on Flange B, chorus, tremolo and pan; the compressor is missing some controls.

## Design rules

- Operate like the original SPX90, in a compact panel.
- Leave out features that only make sense with hardware, but keep the original look (the POWER switch stays).
- Measurement recordings are never committed.

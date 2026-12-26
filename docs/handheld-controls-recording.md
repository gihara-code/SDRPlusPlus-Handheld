# Controls and recording (0.9 experimental)

## Controls (menu → Controls)

| Item | What it does |
|---|---|
| Profile | Auto detect (from the device tree), RG35XX H, R36S, X55, Mangmi Air X or Custom. The profile sets where the face buttons are said to be |
| Swap A/B, Swap X/Y | Independent swaps, applied before any binding |
| Button mapping | Press the button to use for a function; the function that held it takes the old one |
| Shortcuts | Record, Mute, Scan, Seek up/down, Save memory, Spectrum view: a single unused button or a two-button combination. LEFT clears |
| Test controller | Shows what is being pressed |
| Reset defaults | Restores everything |

Default: A confirm, B back, X filter, Y memories, Start menu, Select mute, L1/L2 previous/next memory, R1/R2 seek, R3 mouse, **Select + Y start/stop recording**.

The D-pad is fixed, and **holding L1 + R1 for 3 s restores the defaults**, so a bad mapping cannot lock the menus. The configuration is stored under `handheldControls` in `config.json`; invalid parts fall back to the defaults.

The gamepad mapping itself is the one of the system (SDL database). gptokeyb keyboard events and the gamepad are merged before the mapping, so a press is not counted twice.

## Recording (menu → Recording)

Records the demodulated audio before volume and mute, as WAV (PCM16), MP3 (CBR 64–320 kbit/s, default 128) or FLAC (level 0–8, default 0). Channels: Auto (stereo for WFM stereo), Mono or Stereo. Pre-record: Off, 5, 10, 30 or 60 s of audio from before the button was pressed; it is discarded when the frequency or the mode changes.

A red REC indicator with the time is shown in the top bar. A recording ends when stopped, when the receiver stops, after 30 s without audio (dongle pulled), when the medium is nearly full or on a write error. Files are split before 1900 MB and when the audio sample rate changes.

Encoding and disk writes run in their own thread; the capture never waits for the disk. If the writer falls more than 2 s behind, the recording is closed as incomplete and reception goes on.

File names, metadata and index: [recording-metadata.md](recording-metadata.md).

Test and tuning variables: `SDRPP_REC_MIN_FREE_MB` (default 64), `SDRPP_REC_MAX_FILE_MB` (default 1900), `SDRPP_HANDHELD_SCRIPT` (scripted button presses, e.g. `5:select+y;65:select+y;70:quit`).

## Libraries

| Library | Version (Debian buster arm64) | License | Linking |
|---|---|---|---|
| libmp3lame | 3.100-2+b1 | LGPL-2+ | shared, bundled in the package |
| libFLAC | 1.3.2-3+deb10u2 | BSD-3-Clause (libFLAC) | shared, bundled |
| libogg | 1.3.2-1+b1 | BSD-3-Clause | shared, bundled |

The RG35XXH package script (`tools/cross-build/package-gles.py`) copies their license texts into `licenses/`. FFmpeg is not used.

`core/CMakeLists.txt` enables each encoder only if its library is found; a build without them offers WAV only. The cross-build sysroot needs the `libmp3lame-dev`, `libflac-dev` and `libogg-dev` arm64 packages.

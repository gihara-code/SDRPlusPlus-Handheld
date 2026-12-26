# Controls and recording (0.9 experimental)

## Controls (menu → Controls)

| Item | What it does |
|---|---|
| Profile | Auto detect (from the device tree), RG35XX H, R36S, X55, Mangmi Air X or Custom. The profile sets where the face buttons are said to be |
| Swap A/B, Swap X/Y | Independent swaps, applied before any binding |
| Button mapping | Press the button to use for a function; the function that held it takes the old one |
| Shortcuts | Record, Mute, Scan, Seek up/down, Save memory, Spectrum view: a single unused button or a two-button combination. LEFT clears. Select + Start (exit) and L1 + R1 (restore) are refused; a single button and a combination that starts with it replace each other; a combination wins over a single shortcut on its last button |
| Test controller | Shows what is being pressed |
| Reset defaults | Restores everything |

Default: A confirm, B back, X filter, Y memories, Start menu, Select mute, L1/L2 previous/next memory, R1/R2 seek, R3 mouse, **Select + Y start/stop recording**.

Menu hints show the button to press on the device, swaps included. A button held while the mapping changes does nothing until released.

The D-pad is fixed, and **holding L1 + R1 for 3 s restores the defaults**, so a bad mapping cannot lock the menus. The configuration is stored under `handheldControls` in `config.json`; invalid parts fall back to the defaults.

The gamepad mapping itself is the one of the system (SDL database). gptokeyb keyboard events and the gamepad are merged before the mapping, so a press is not counted twice.

## Recording (menu → Recording)

Records the demodulated audio before volume and mute, as WAV (PCM16), MP3 (CBR 64–320 kbit/s, default 128) or FLAC (level 0–8, default 0). Channels: Auto (stereo for WFM stereo), Mono or Stereo. Pre-record: Off, 5, 10, 30 or 60 s of audio from before the button was pressed; it is discarded when the frequency or the mode changes. The station name and RDS of a recording are cleared then too, so they are those of the last station tuned (earlier ones are in `rds_change` events).

A red REC indicator with the time is shown in the top bar. A recording ends when stopped, when the receiver stops, after 30 s without audio (dongle pulled), when the medium is nearly full or on a write error. Files are split before 1900 MB and when the audio sample rate changes.

Encoding and disk writes run in their own thread; the capture never waits for the disk. If the writer falls more than 2 s behind, the recording is closed as incomplete and reception goes on.

File names, metadata and index: [recording-metadata.md](recording-metadata.md).

Test and tuning variables: `SDRPP_REC_MIN_FREE_MB` (default 64), `SDRPP_REC_MAX_FILE_MB` (default 1900), `SDRPP_HANDHELD_SCRIPT` (scripted button presses, e.g. `5:select+y;65:select+y;70:quit`).

## Libraries

MP3 and FLAC need `-DOPT_RECORDER_CODECS=ON` (the GLES build scripts pass it); without it the recorder offers WAV only.

| Library | Version (Debian buster arm64) | License | Linking |
|---|---|---|---|
| libmp3lame | 3.100-2+b1 | LGPL-2+ | shared, bundled in the package |
| libFLAC | 1.3.2-3+deb10u2 | BSD-3-Clause (libFLAC) | shared, bundled |
| libogg | 1.3.2-1+b1 | BSD-3-Clause | shared, bundled |

The RG35XXH package script (`tools/cross-build/package-gles.py`) copies their license texts into `licenses/`. FFmpeg is not used.

`core/CMakeLists.txt` enables each encoder only if its library is found; a build without them offers WAV only. The cross-build sysroot needs the `libmp3lame-dev`, `libflac-dev` and `libogg-dev` arm64 packages.

## Measured on the RG35XX H (2026-12-26)

WFM stereo with RDS, 1.024 MS/s, 30 fps, 7.355 MHz on a Fitipower FC0013 (noise only), ROCKNIX 20261101. CPU is the process total (100 % = one core); "writer" is the `rec-writer` thread.

| Scenario | CPU % | Writer % | RSS MB | Max °C | Audio data |
|---|---|---|---|---|---|
| Previous version | 90.1 | - | 345 | 49.7 | - |
| New, not recording | 90.1 | 0 | 353 | 51.1 | - |
| Pre-record 60 s, not recording | 91.4 | 0 | 355 | 51.8 | - |
| WAV mono | 92.3 | 0.4 | 348 | 50.8 | 96 kB/s (330 MB/h) |
| WAV stereo | 92.2 | 0.5 | 353 | 51.4 | 192 kB/s (659 MB/h) |
| MP3 64 | 98.0 | 5.7 | 360 | 52.0 | 8 kB/s (27 MB/h) |
| MP3 128 | 98.5 | 5.9 | 357 | 52.3 | 16 kB/s (55 MB/h) |
| MP3 320 | 99.2 | 6.4 | 350 | 52.4 | 40 kB/s (137 MB/h) |
| FLAC 0 | 93.4 | 1.2 | 359 | 52.2 | 166 kB/s |
| FLAC 3 | 94.1 | 2.0 | 351 | 52.7 | 152 kB/s |
| FLAC 5 | 95.2 | 3.0 | 361 | 52.8 | 146 kB/s |
| FLAC 8 | 109.2 | 16.2 | 353 | 53.0 | 139 kB/s |
| MP3 128, 9 min, pre-record 30 s | 98.8 | 6.0 | 361 | 53.0 | 16 kB/s |

Every run: 30 fps, 0 audio underruns, 0 dropped samples. RSS varies by several MB between runs. FLAC sizes are for noise, the worst case. AM, NFM, USB and LSB (45 s each, with a 20 s recording) also ran at 30 fps with no underruns. Temperature rose along the series, so compare it loosely.

Not verified: physical button presses (actions were scripted), audio listened to by ear, RDS and WFM with a real station, unplugging the dongle, and the R36S, X55 and Air X.

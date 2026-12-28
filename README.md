# SDRPlusPlus-Handheld

An experimental, community-maintained port of [SDR++](https://github.com/AlexandreRouma/SDRPlusPlus) for ARM64 Linux gaming handhelds. The port adds a gamepad-first interface, compact layouts, a scanner, audio recording, an RTL-SDR-focused package and performance work for small devices running ROCKNIX. It targets handhelds only: there is no PC or Android version.

This repository is source-first: there is no GitHub release yet and no installable archive is tracked. Build the package before installing it.

## Features

- **Handheld interface** driven by the gamepad, with layouts for 1280x720 and 640x480, battery indicator, RDS and a virtual mouse.
- **Scanner:** profiles (current band, FM broadcast, shortwave AM and SSB, airband, marine VHF, custom), sweep of a whole profile with a temporary result list, seek and continuous scan.
- **Recording** of the demodulated audio to WAV, MP3 or FLAC, with pre-record and metadata. See [controls and recording](docs/handheld-controls-recording.md).
- **Configurable controls:** per-device button profiles, remapping and shortcuts.
- **RTL-SDR controls:** sample rate, gain, PPM, direct sampling and guarded bias-T.
- **Native graphics:** Wayland with OpenGL ES 3, without XWayland, GL4ES or Westonpack.

Four modules are built into the package: RTL-SDR Source, Radio, Audio Sink and Frequency Manager.

## Device status

"Tested" means a build ran on the project owner's hardware. It is not a feature-by-feature certification.

| Device | SoC / screen | Status (December 2026) |
|---|---|---|
| Powkiddy X55 | RK3566, 1280x720 | Current build tested with RTL-SDR (FM and shortwave) |
| Anbernic RG35XX H | H700, 640x480 | Current build tested with RTL-SDR |
| R36S | RK3326, 640x480 | Earlier builds measured with RTL-SDR; current build only checked for startup. Clones differ in display and controls |
| Mangmi Air X | SD662, 1280x720 | Earlier builds tested; current build not tested |
| Other ARM64 handhelds | | Reports welcome |

All tests were on ROCKNIX. **ArkOS and dArkOS are not supported:** they have no Wayland session for this build to open on.

## Requirements

- A 64-bit ARM (`aarch64`) handheld running ROCKNIX.
- An RTL-SDR receiver, a suitable USB host/OTG adapter and adequate USB power. Bias-T puts voltage on the antenna connector; enable it only for hardware designed for it.
- For building: Linux (or Windows with WSL, Ubuntu) with root access.

## Build

The packages are cross-compiled with clang against a Debian 10 arm64 sysroot; Docker is not needed. Prepare the machine once, following [the cross-build notes](tools/cross-build/README.md) (those notes are in Portuguese). Then, as root, from the repository root:

```bash
bash tools/optimization/build.sh x55      # or: rg35xxh, r36s, airx
```

This compiles, packages and runs the tests under QEMU. The result is `../SDRPlusPlus-Handheld-build/dist-gles-<device>/dist/sdrpp-<device>-gles.zip`.

## Install

1. Shut down the handheld and open the card partition that holds the ROCKNIX `ports` directory.
2. Extract the ZIP directly into `ports`.
3. Check that the launcher (for example `SDR++ X55 Wayland.sh`) and its `sdrpp-<device>/` folder are there.
4. Boot, connect the RTL-SDR to the host/OTG port and start the entry from Ports.

Settings are created on first launch in `sdrpp-<device>/conf/`; keep that folder when updating. Output goes to `log.txt` in the same place.

## Default controls

| Input | Action |
|---|---|
| D-pad left/right | Tune; change values in menus |
| D-pad up/down | Change tuning step; move in menus |
| A / B | Confirm or quick radio menu / back, stop scanning |
| X / Y | Filter bandwidth / memories (context actions in the scanner) |
| L1 / L2 | Previous / next memory |
| R1 / R2 | Seek up / down |
| Select | Mute; with up/down, zoom the spectrum |
| Select + Y | Start / stop recording |
| Start | Main menu; hold for the spectrum-only view |
| Select + Start | Exit |
| R3 | Virtual mouse |
| Hold L1 + R1 for 3 s | Restore default controls |

Everything except the D-pad can be changed under **Menu → Controls**.

## Known limitations

- Scanner results are temporary, and weak entries near the threshold can be noise. Raise the threshold under Scanner → Advanced if so.
- "Adjust reception" for a scan result tends not to suggest a narrower filter.
- If the dongle refuses a frequency, reception stays on the previous one while the screen shows the requested one.
- RK3326 defaults favor mono FM, a lower sample rate, smaller FFTs and a 30 FPS cap.
- The package depends on ARM64 and on the glibc and library versions recorded in its `build-info.json`.
- The older PortMaster/Westonpack launchers in `ports/` are kept but no longer maintained or tested.

## Contributing and test reports

New-device reports are especially useful, including failures. Please use the issue templates and attach a redacted `log.txt`. See [CONTRIBUTING.md](CONTRIBUTING.md) before sending changes.

## License and attribution

SDR++ and this derivative source tree retain the upstream GPL-3.0 license text in [`license`](license). This project is not affiliated with or endorsed by the SDR++ project, ROCKNIX, PortMaster, or handheld manufacturers.

The package builder collects the license/copyright files for bundled shared libraries into its `licenses/` directory. System graphics and audio libraries (and, for the legacy launchers, PortMaster and Westonpack) are external runtime components and are not vendored by this repository. See [Origin, licenses, and release review](docs/LICENSING.md) before distributing binaries.

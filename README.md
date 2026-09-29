# SDRPlusPlus-Handheld

An experimental, community-maintained port of [SDR++](https://github.com/AlexandreRouma/SDRPlusPlus) for ARM64 Linux gaming handhelds. The port adds a gamepad-first interface, compact layouts, PortMaster launchers, an RTL-SDR-focused package, and performance changes for small devices running ROCKNIX.

This repository is source-first. There is no GitHub release yet, and no current installable archive is tracked in the repository. Build the package described below before installing it.

## Project status

The source is based on SDR++ 1.1.0 at upstream commit [`052167962dbf9adc2a02825f2f428e7613255d50`](https://github.com/AlexandreRouma/SDRPlusPlus/commit/052167962dbf9adc2a02825f2f428e7613255d50). The local Git history begins with an imported baseline rather than the upstream repository's full ancestry.

"Confirmed" below means that the project owner ran a version of this port on physical hardware. It does not mean that every feature in the current development tree has been regression-tested.

| Device | Firmware | Physical-test status | What is actually recorded |
|---|---|---|---|
| Powkiddy X55 | ROCKNIX | **Confirmed** | Earlier 0.4/0.6 packages launched; the handheld UI, native controls/virtual mouse, RTL-SDR reception, and audio were exercised. The current 0.8 worktree still needs a full device regression test. |
| R35S | ROCKNIX | **Confirmed** | 640x480 UI launch and FM reception were reported. Mono FM removed the observed audio clicking; buttons were read from `/dev/input`. Analog behavior depends on the selected device tree and remains incompletely verified. |
| Anbernic RG35XX H | ROCKNIX | **Confirmed test, details needed** | The project owner confirms a physical test, but this repository does not yet record the package variant, revision, dongle, logs, or feature-by-feature result. There is no dedicated RG35XX H launcher. |
| R36S | — | **Not tested — test requested** | The `ports/r36s` profile is an experimental candidate only. R36S clones may differ in display and controls. Do not report it as confirmed compatible. |
| Other ARM64 handhelds | — | **Community testing requested** | Open a **New device test** issue with the requested hardware and log details. |

Historical evidence is retained as metadata under `backups/`; generated archives are intentionally not kept in the source tree.

## What differs from upstream SDR++

The local commits and current worktree add or change:

- a gamepad-first handheld UI with 1280x720 and compact sub-960-pixel layouts;
- band presets, memories, FFT-based seek/scan, a virtual mouse, RDS presentation, and handheld audio/source controls;
- GLFW/SDL mapping fallbacks and direct Linux `evdev` input when GLFW cannot see the controller;
- an audio jitter FIFO and lower-cost defaults for RK3326-class devices;
- RTL-SDR options used by the handheld UI, including sample rate, gain, PPM, direct sampling, and guarded bias-T control;
- PortMaster/Westonpack launchers, configuration defaults, packaging, smoke tests, screenshots, and small C++ tests.

Only four modules are built into the handheld package: RTL-SDR Source, Radio, Audio Sink, and Frequency Manager. The rest of the upstream source remains in the repository but is disabled by the handheld build script.

## Requirements

For the handheld:

- a 64-bit ARM (`aarch64`) Linux handheld running ROCKNIX;
- PortMaster with `control.txt` and the `weston_pkg_0.2.squashfs` runtime;
- an RTL-SDR receiver, an appropriate USB host/OTG adapter, and adequate USB power;
- enough free space for the extracted package and its bundled ARM64 libraries.

Only RTL-SDR hardware is packaged. Other SDR families present in the upstream source are not built or validated here. Bias-T can put voltage on the antenna connector; enable it only for hardware that is designed for it.

For building:

- Docker with permission to run containers;
- native ARM64 Docker support or ARM64 emulation/binfmt on the build host;
- network access while building the builder image for the first time.

See [Building and packaging](docs/BUILDING.md) for the exact, repository-backed process.

## Build a package

The scripts expect an ARM64 builder image. The repository contains its Dockerfile, but the default image ID in `build.sh` refers to the author's local cached image. On a new machine, build and select the image explicitly:

```bash
docker build --platform=linux/arm64 \
  -t sdrpp-handheld-builder \
  -f ports/x55/Dockerfile .
```

Build the X55 package:

```bash
SDRPP_BUILDER_IMAGE=sdrpp-handheld-builder \
  bash ports/x55/build.sh all
```

Output: `build-x55/dist/sdrpp-x55.zip`.

Build the experimental R35S/R36S-profile package (physically confirmed on R35S, **not** on R36S):

```bash
SDRPP_BUILDER_IMAGE=sdrpp-handheld-builder \
  bash ports/r36s/build.sh all
```

Output: `build-r36s/dist/sdrpp-r36s.zip`. Both profiles compile the same ARM64 executable; their launchers, defaults, display settings, and package names differ.

## Install on the handheld card

These steps describe the layout produced by the existing package scripts:

1. Shut down the handheld and mount the card/partition that contains the ROCKNIX `ports` directory on your computer.
2. Extract the appropriate generated ZIP directly into that `ports` directory.
3. For X55, verify that `ports/SDR++ X55.sh` and `ports/sdrpp-x55/` exist.
4. For the R35S profile, verify that `ports/SDR++ R35S-R36S.sh` and `ports/sdrpp-r36s/` exist. The name is historical and does **not** confirm R36S support.
5. Ensure PortMaster is installed. The launcher asks PortMaster for `weston_pkg_0.2.squashfs`; if the handheld is offline, that runtime must already exist under PortMaster's `libs/` directory.
6. Safely unmount the card, boot ROCKNIX, connect the RTL-SDR through the host/OTG port, and start the matching entry from Ports.

Settings are created on first launch in `sdrpp-x55/conf/` or `sdrpp-r36s/conf/` and should be preserved during updates. Launcher and application output is written to `log.txt` in that package directory.

There is not enough checked-in information to give a separate RG35XX H installation procedure. Before the first release, the tested package variant and card layout need to be recorded.

## Current control mapping

This is the mapping implemented by the current source and `.gptk` profiles. Firmware mappings and device trees can change what the application receives, so unverified devices must report their actual results.

| Input | Current action |
|---|---|
| D-pad left/right | Tune; change values in menus |
| D-pad up/down | Change tuning step; navigate menus |
| A | Open quick radio menu; confirm |
| B | Back; stop scanning from the main screen |
| X | Cycle filter bandwidth; context action in Scanner |
| Y | Open Memories; context action to save a memory |
| L1/L2 | Previous/next memory |
| R1/R2 | Seek up/down |
| Select | Mute on release; Select + up/down zooms the spectrum |
| Start | Main menu; hold for the spectrum-only view |
| Left stick | Continuous tuning and menu scrolling when native axes are available |
| Right stick | Fine tuning/zoom; moves the virtual mouse while it is enabled |
| R3 | Toggle the virtual mouse |

The PortMaster exit shortcut is normally Select + Start. A fallback gptokeyb profile can be enabled with `GPTK_PROFILE=fallback` in the installed package's `controls.cfg`; analog-only behavior is unavailable in that fallback.

## Known limitations

- The current 0.8 development worktree has automated coverage and desktop smoke results, but it has not been fully regression-tested on every confirmed device.
- Smoke tests use Xvfb/llvmpipe without an SDR, real audio device, gamepad, battery, USB power constraints, or the handheld graphics stack.
- R36S is untested. Its name in paths and launchers is not a compatibility claim.
- RG35XX H test details and a dedicated package profile are absent.
- RK3326 defaults favor mono FM, a lower RTL-SDR sample rate, smaller FFTs, and a 30 FPS cap. Performance varies by firmware and device tree.
- Controller discovery may fall back to `/dev/input`; permissions and mappings differ between firmware builds.
- The package is tied to ARM64 and the library/GLIBC expectations recorded in its generated `build-info.json`.
- Build reproducibility is incomplete: the Dockerfile's external base image uses the moving `aarch64-latest` tag, while the scripts' default digest is only useful if that exact image already exists locally.

For device-specific diagnostics and additional controls, see [the X55 notes](ports/x55/README.md) and [the R35S/R36S-profile notes](ports/r36s/README.md).

## Contributing and test reports

New-device reports are especially useful, including failures. Please use the issue templates and attach a redacted `log.txt`. See [CONTRIBUTING.md](CONTRIBUTING.md) before sending changes.

## License and attribution

SDR++ and this derivative source tree retain the upstream GPL-3.0 license text in [`license`](license). This project is not affiliated with or endorsed by the SDR++ project, ROCKNIX, PortMaster, or handheld manufacturers.

The package builder collects the license/copyright files for bundled shared libraries into its `licenses/` directory. Westonpack, PortMaster, gptokeyb, GL4ES, and system graphics/audio libraries are external runtime components and are not vendored by this repository. See [Origin, licenses, and release review](docs/LICENSING.md) before distributing binaries.

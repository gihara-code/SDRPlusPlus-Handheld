# Building and packaging

This document describes the build path that exists in this repository. It does not describe a hypothetical native or cross-compilation setup.

## Build environment

`ports/x55/Dockerfile` creates an ARM64 Ubuntu-based builder and installs the dependencies used by the handheld target. It builds rtl-sdr 2.0.3 and RtAudio 6.0.1, while FFTW, VOLK, GLFW, zstd, ALSA, libusb, Mesa, Xvfb, and packaging tools come from the base distribution.

The Dockerfile starts from `ghcr.io/monkeyx-net/portmaster-build-templates/portmaster-builder:aarch64-latest`. That tag is not pinned in this repository. Record the resolved base digest before a release if reproducibility matters.

Build the image from the repository root:

```bash
docker build --platform=linux/arm64 \
  -t sdrpp-handheld-builder \
  -f ports/x55/Dockerfile .
```

The host must be ARM64 or have ARM64 binfmt/QEMU support configured for Docker. The repository does not contain a setup script for binfmt.

## X55 package

```bash
SDRPP_BUILDER_IMAGE=sdrpp-handheld-builder \
  bash ports/x55/build.sh all
```

The build script mounts the source read-only at `/src`, writes to `build-x55/`, disables networking in the compile/package container, and builds only these modules:

- `rtl_sdr_source`
- `radio`
- `audio_sink`
- `frequency_manager`

The pipeline runs the small C++ tests, configures CMake, builds the executable and modules, stages resources and runtime libraries, collects license files, patches ELF RPATHs, runs the launcher fixture and Xvfb smoke test, then creates:

```text
build-x55/dist/sdrpp-x55.zip
build-x55/dist/sdrpp-x55-source.tar.gz
build-x55/dist/SHA256SUMS
```

`compile`, `package`, and `screenshots` may be selected instead of `all`. `package` requires a compatible existing `build-x55/cmake/` output.

## R35S/R36S-profile package

```bash
SDRPP_BUILDER_IMAGE=sdrpp-handheld-builder \
  bash ports/r36s/build.sh all
```

This first calls the X55 compile path because both profiles use the same executable. It then stages the R35S/R36S-profile launcher and defaults in `build-r36s/` and creates:

```text
build-r36s/dist/sdrpp-r36s.zip
build-r36s/dist/sdrpp-r36s-source.tar.gz
build-r36s/dist/SHA256SUMS
```

The package name and directory remain `r36s` for compatibility with the existing scripts. Physical validation on R35S does not imply validation on R36S.

## What is inside a binary package

The existing `package.py` stages:

- one PortMaster launcher next to the package directory;
- `sdrpp.aarch64` and `libsdrpp_core.so`;
- the four modules listed above;
- required non-system ARM64 shared libraries discovered with `ldd`;
- `root/res` resources;
- default application and RTL-SDR configuration;
- native and fallback gptokeyb profiles;
- the port README, PortMaster metadata, `build-info.json`, smoke result, and collected licenses.

The package deliberately leaves system C/C++, ALSA, X11/Wayland, OpenGL/EGL/GLES, SDL2, and related graphics libraries to ROCKNIX/Westonpack. `dependencies.txt` records how staged ELF dependencies resolved in the builder.

## Tests that do not prove hardware support

The launcher fixture tests first-run configuration, paths with spaces, gamepad mapping handoff, fallback profiles, working directory, cleanup, and exit propagation. The C++ tests cover the audio stream/FIFO, RDS text state, controls/virtual mouse, bands, scanner, and mapping parser. The smoke test launches the ARM64 package under Xvfb/llvmpipe with fake audio/USB conditions.

These tests do not exercise a physical display, USB controller, RTL-SDR, ALSA device, gamepad, PortMaster installation, power delivery, or device tree. Record those separately in a new-device issue.

## Known manual or missing steps

- A fresh machine must build the Docker image and pass `SDRPP_BUILDER_IMAGE`; the default image hash in the scripts is not downloaded automatically.
- ARM64 container emulation setup is external to this repository.
- PortMaster and `weston_pkg_0.2.squashfs` are not included in the package.
- No dedicated RG35XX H profile or documented card layout exists yet.
- There is no handheld-specific GitHub Actions workflow in this tree.
- A release operator must verify the ZIP contents, hashes, source offer, license directory, and physical-device results before publishing.

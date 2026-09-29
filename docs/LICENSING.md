# Origin, licenses, and release review

This is an engineering inventory, not legal advice. It records what the repository and current package script actually contain; it does not assign new licenses to third-party work.

## Source origin

- Upstream project: [AlexandreRouma/SDRPlusPlus](https://github.com/AlexandreRouma/SDRPlusPlus)
- Declared source base: SDR++ 1.1.0, commit `052167962dbf9adc2a02825f2f428e7613255d50`
- Local history: imported baseline commit `92931a6`, followed by handheld-port commits; the full upstream Git ancestry is not present
- Original upstream README and contribution guide: `UPSTREAM_README.md` and `UPSTREAM_CONTRIBUTING.md`

The root `license` file is the GPL version 3 text inherited with SDR++. The handheld changes are modifications to that source tree; no separate license has been selected for third-party code.

## Source bundled in the repository

The repository includes upstream SDR++ source and vendored components already present in that snapshot, including libcorrect, Dear ImGui/STB code, nlohmann JSON, and RapidJSON/Discord RPC code. Their own copyright and license notices must remain intact. `core/libcorrect/LICENSE` is separately present and is copied into binary packages.

This review did not establish a complete machine-readable software bill of materials for every vendored source file. Do not replace their notices with the repository's GPL text or assume that every file has the same copyright holder.

## Libraries bundled by the package

`ports/x55/package.py` discovers non-system ELF dependencies and copies both the libraries and their available license/copyright files into `sdrpp-*/licenses/`. The current local package contains notices for:

- SDR++ and libcorrect;
- FFTW (`libfftw3f`), VOLK, GLFW, zstd, RtAudio, rtl-sdr, libusb, libudev, libbsd, and ORC.

The exact library set is determined by `ldd` in the builder. Debian/Ubuntu package copyright files are copied where available; rtl-sdr and RtAudio license texts are installed explicitly by the Dockerfile. Review the generated `licenses/`, `dependencies.txt`, and `build-info.json` for every release because a changed builder can change both binaries and notices.

The presence of a license text in the package is not, by itself, a compatibility determination. In particular, confirm the grants and source-distribution obligations for the exact rtl-sdr, FFTW, VOLK, and other binary versions before publishing a release.

## External components not redistributed here

The launchers use PortMaster, gptokeyb, Westonpack, GL4ES/graphics libraries, and ROCKNIX system components. The package script treats core system, graphics, Wayland/X11, SDL2, C/C++, and ALSA libraries as external. Their installation and licensing remain with their respective projects/distributions.

The Dockerfile also depends on an external PortMaster builder base image. Its `aarch64-latest` tag is moving and its contents/licenses must be reviewed separately if the builder image itself is redistributed.

## Pre-release license checklist

- Keep `license`, `core/libcorrect/LICENSE`, source-file notices, and attribution links.
- Build the source archive and binary ZIP from the same reviewed commit.
- Confirm that the source archive is complete for the shipped GPL-covered binaries.
- Inspect every generated file in `sdrpp-*/licenses/`; do not silently skip a dependency whose notice cannot be found.
- Record exact dependency and builder-image digests instead of relying only on moving tags.
- Do not bundle PortMaster/Westonpack/gptokeyb/ROCKNIX files unless their redistribution terms have been checked.
- Have a qualified reviewer resolve any license-compatibility uncertainty before the first public binary release.

---
name: New device test
about: Report a pass or failure on a handheld not yet fully validated
title: "[Device test] MODEL / ROCKNIX VERSION"
labels: "device-test"
assignees: ""
---

## Hardware and software

- Handheld manufacturer and exact model/revision:
- ROCKNIX version/build date:
- Architecture reported by `uname -m`:
- Package used (`x55` or `r36s`) and port version/commit:
- Display resolution:
- Device tree selected in ROCKNIX, if applicable:
- SDR dongle model, tuner, and USB/OTG adapter or powered hub:

## Installation and startup

- Card partition/path where the package was extracted:
- Did the Ports entry appear? Yes / No
- Did SDR++ reach the main screen? Yes / No
- If not, what happened (return to menu, black screen, crash, other)?

## Test results

Please use **Pass**, **Fail**, or **Not tested**, with a short note.

- SDR device detected:
- Reception/tuning (include mode and frequency, but no sensitive location data):
- Audio output and stability:
- D-pad and A/B/X/Y:
- L1/L2/R1/R2 and Select/Start:
- Left/right analog sticks and L3/R3:
- Virtual mouse:
- Menus/readability at the native resolution:
- Suspend/resume and clean exit:

## Logs and evidence

Attach the package's `log.txt` and, if available, `build-info.json`. Remove usernames, local paths, device serials, network addresses, tokens, and any other personal information first.

## Additional notes

Include workarounds, screenshots without personal information, and anything that differed from the documented mapping. A failed test is valuable and will not be recorded as compatibility.

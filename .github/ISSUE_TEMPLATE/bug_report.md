---
name: Handheld bug report
about: Report a reproducible problem with the handheld port
title: "[Bug] Short description"
labels: "bug"
assignees: ""
---

## Environment

- Handheld manufacturer and exact model/revision:
- ROCKNIX version/build date:
- Architecture reported by `uname -m`:
- Package (`x55` or `r36s`), port version, and commit if self-built:
- SDR dongle model/tuner:
- USB/OTG adapter or powered hub:
- Audio output selected:
- Display resolution and ROCKNIX device tree, if relevant:

## Problem

Describe what happened and what you expected. Include exact steps from power-on or launch to the failure.

## Functional state

Use **Works**, **Broken**, or **Not tested**, then add a short note.

- Initialization / reaches main screen:
- SDR detection and reception:
- Audio:
- D-pad and face buttons:
- Shoulder buttons, Select, and Start:
- Analog sticks and stick clicks:
- Virtual mouse:

## Frequency and settings

If relevant, include mode, sample rate, FFT size/rate, stereo/mono, selected output, and whether native or fallback controls were used. Do not include sensitive location data.

## Logs

Attach the installed package's `log.txt` and `build-info.json`. If self-built, include the command and relevant build/smoke output. Redact usernames, personal paths, device serials, network addresses, tokens, and keys.

## Regression

- Did an earlier package work? Which version?
- Does the problem happen after removing only a temporary copy of `conf/` and allowing clean defaults to be created? Back up your settings first.

## Additional evidence

Add screenshots or a short video if they help and contain no personal information.

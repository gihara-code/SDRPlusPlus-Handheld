# Contributing

Thanks for helping make SDR++ usable on more Linux handhelds.

Before changing code, open or reference an issue that describes the device, ROCKNIX version, architecture, SDR hardware, and observed behavior. New-device results are useful even when the application does not launch.

Keep pull requests focused. Explain the hardware problem, avoid device-specific assumptions in shared code, and update the relevant launcher/configuration documentation. Do not mark hardware or controls as supported unless you tested them on the named device or clearly identify another tester's report.

Run the launcher fixtures and the build/package tests described in [docs/BUILDING.md](docs/BUILDING.md). Include the commands and results in the pull request. Physical changes should also include a redacted `log.txt` and a short reception/audio/control test matrix.

Do not commit build trees, generated packages, personal configuration, device serials, access tokens, private keys, or logs containing private paths. Keep third-party copyright and license notices intact; see [docs/LICENSING.md](docs/LICENSING.md).

The upstream SDR++ contribution notes are preserved in [UPSTREAM_CONTRIBUTING.md](UPSTREAM_CONTRIBUTING.md). Changes intended for general SDR++ should be proposed upstream when practical.

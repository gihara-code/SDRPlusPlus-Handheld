# Recording and metadata format

SDR++ Handheld 0.9 records the demodulated audio (never IQ) and writes a description of each recording for later use by another program. Nothing here needs SDR++ to be read: it is UTF-8 JSON.

Schema name `sdrpp-handheld.recording`, version `1.0`. A machine-readable JSON Schema is in [recording-metadata.schema.json](recording-metadata.schema.json).

## Files

In the recordings folder (default `/storage/roms/sdrpp-recordings` on ROCKNIX, `<app>/recordings` elsewhere):

| File | Contents |
|---|---|
| `20261226_113000_99.700MHz_WFM_STATION.wav` / `.mp3` / `.flac` | Audio. Date and time are local. Existing files are never overwritten (`_2`, `_3`...) |
| `<same name>.json` | Primary metadata of that file |
| `recordings.jsonl` | One line per finished recording; a cache that can be rebuilt from the `.json` files |

Paths inside the files are relative to the folder, so the folder can be copied as a whole.

A sidecar is written when the recording starts (`state: "recording"`), updated about every 10 s, and finalized when the file closes. Writes are atomic (temporary file and rename). At the next start of the program, sidecars still in `recording` state become `incomplete` with `finalization.reason = "interrupted"`, WAV headers are repaired and the index is rebuilt.

## Compatibility rules for readers

- Ignore unknown fields. A minor version (`1.x`) only adds fields; a major version may change meanings.
- `null` means "not available". Nothing is estimated or invented.
- Levels are **dBFS from the FFT, uncalibrated**. They are not dBm and must not be compared between receivers or gain settings.

## Sidecar

Required in every file: `schema`, `schema_version`, `recording_id`, `session_id`, `part`, `state`, `finalization`, `audio_file`, `metadata_file`, `size_bytes`, `time`, `audio`, `events`, `events_truncated`. The remaining sections are always written by the program but a reader should treat them as optional.

| Field | Type | Meaning |
|---|---|---|
| `recording_id` | string (UUID v4) | This file |
| `session_id` | string (UUID v4) | Listening session; files split from it share it |
| `part` | integer ≥ 1 | Order within the session |
| `state` | `recording`, `complete`, `incomplete` | |
| `finalization.reason` | string or null | `user`, `shutdown`, `format_change`, `size_limit`, `receiver_stopped`, `no_audio`, `disk_full`, `write_error`, `directory_unavailable`, `encoder_error`, `overload`, `interrupted` |
| `finalization.finalized` | boolean | The encoder closed the file normally |
| `finalization.recovered` | boolean | Marked after an interruption |
| `audio_file`, `metadata_file` | string | File names relative to the folder |
| `size_bytes` | integer or null | Size of the audio file |

### `time`

`start_utc`, `end_utc` (ISO 8601 with milliseconds and `Z`; `end_utc` null until finalized), `utc_offset_minutes` (local timezone at the start), `duration_s` (audio in the file, including pre-record).

`start_utc` is when recording was requested. With pre-record the first `audio.preroll_recorded_s` seconds of the file were heard before it.

### `audio`

`format` (`WAV`, `MP3`, `FLAC`), `encoder`, `encoder_version`, `bitrate_kbps` (MP3), `flac_level` (FLAC), `sample_rate_hz` (stored), `input_sample_rate_hz`, `channels`, `bits_per_sample` (null for MP3), `duration_s`, `preroll_configured_s`, `preroll_recorded_s`, `dropped_samples` (frames lost because the writer could not keep up), `peak_dbfs`, `rms_dbfs`, `clipped_samples`.

The audio is taken after demodulation and filtering and **before volume and mute**.

### `rf`

Last known receiver settings: `tuned_frequency_hz`, `center_frequency_hz`, `band`, `source`, `mode`, `filter_bandwidth_hz`, `squelch_enabled`, `squelch_level_db`, `deemphasis_us`, `stereo`, `rds_enabled`, `iq_sample_rate_hz`, `tuner_gain_db` (null with tuner AGC), `tuner_agc`, `rtl_agc`, `offset_tuning`, `direct_sampling`, `ppm`, `bias_tee`. Changes during the recording are in `events`.

### `signal`

`level_unit`, `level_source`, `snr_unit`, `snr_source`, `level_last`, `level_min/max/mean`, `noise_floor_min/max/mean`, `snr_last`, `snr_min/max/mean`, `samples` (number of measurements, about 4 per second), `signal_losses`, `audio_interruptions`. Statistics cover the time after the start, not the pre-record.

### `station`

`name` (from RDS PS), `memory_name` (saved memory in use), `callsign`, `country`, `language`, `service`, `transmission_type`, `notes`, and `rds` (`pi` as 4 hex digits, `ps`, `pty` as number, `radiotext`, `alternate_frequencies_hz`) or null.

`callsign`, `country`, `language`, `service`, `transmission_type`, `notes` and `alternate_frequencies_hz` are reserved for a schedule database (EiBi, Aoki, HFCC) and are always null in 1.0.

### `receiver_hardware`

`device_model`, `board`, `soc` (from the device tree), `architecture`, `controller_profile`, `dongle` (`manufacturer`, `product`, `tuner`, `usb_id`, `serial`). `serial` is null unless the listener enables it.

### `antenna`, `frontend`

`antenna`: `type`, `model`, `length_m`, `orientation`. `frontend`: `filters`, `amplifiers`. Values come from `station.json`.

### `software`

`application`, `version`, `sdrpp_version`, `git_commit`, `os_name`, `os_version`, `kernel`, `librtlsdr_version`.

### `location`

Null unless enabled in **Recording → Station data** (off by default). Manual only: `station_name`, `latitude`, `longitude` (decimal degrees), `altitude_m`, `accuracy_m`, `locality`, `country`, `source` (`"manual"`; a future GPS uses another value), `maidenhead` (6 characters or null). No network or IP-based positioning exists.

### `manual`

`operator`, `station`, `antenna`, `equipment`, `locality`, `comments`, `rating`, `sinpo`, `tags` (array). Filled by editing `station.json` in the app folder; its `location`, `antenna`, `frontend` and `manual` sections are copied into each new recording.

### `events`

Array, oldest first, at most 500 (`events_truncated` then true). Each has `type`, `utc` and `position_s` (seconds from the start of the audio file, pre-record included).

| `type` | Extra fields |
|---|---|
| `frequency_change` | `from_hz`, `to_hz` (after the tuning stays still for 1 s) |
| `mode_change`, `band_change`, `bandwidth_change`, `gain_change`, `agc_change`, `squelch_change`, `stereo_change`, `bias_tee_change`, `iq_sample_rate_change` | `field`, `from`, `to` |
| `rds_change` | `ps`, `pi` |
| `signal_lost`, `signal_recovered` | `snr_db` (lost below 3 dB for 3 s, recovered at 6 dB) |
| `audio_interrupted`, `audio_resumed` | |
| `audio_sample_rate_change` | `from_hz`, `to_hz` (the file ends and a new part starts) |
| `overload` | `dropped_samples` |

## Index (`recordings.jsonl`)

One JSON object per line: `schema_version`, `recording_id`, `session_id`, `part`, `audio_file`, `metadata_file`, `state`, `size_bytes`, `start_utc`, `duration_s`, `format`, `frequency_hz`, `mode`, `station`. A reader should skip a line that does not parse (power loss) and, if it finds a repeated `recording_id`, keep the last one. The sidecar is authoritative.

## Checking and rebuilding

```sh
python3 tools/recordings/recordings.py check  <folder>
python3 tools/recordings/recordings.py rebuild <folder>
```

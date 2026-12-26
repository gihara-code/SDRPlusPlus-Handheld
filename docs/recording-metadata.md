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

`start_utc` is when the first sample of the file was heard. With pre-record it is earlier than the moment recording was requested, by `audio.preroll_recorded_s` seconds.

### `audio`

`format` (`WAV`, `MP3`, `FLAC`), `encoder`, `encoder_version`, `bitrate_kbps` (MP3), `flac_level` (FLAC), `sample_rate_hz` (stored), `input_sample_rate_hz`, `channels`, `bits_per_sample` (null for MP3), `duration_s`, `preroll_configured_s`, `preroll_recorded_s`, `dropped_samples` (frames lost because the writer could not keep up), `peak_dbfs`, `rms_dbfs`, `clipped_samples`, `capture_gain_db`.

`capture_gain_db` is the level applied to the audio before it was stored: -12 in AM, DSB, USB, LSB and CW (their automatic gain control peaks above full scale), 0 otherwise. A mode change during a recording adds a `capture_gain` event with the new value. The level, peak and RMS figures describe the stored file.

The audio is taken after demodulation and filtering and **before volume and mute**.

### `rf`

Last known receiver settings: `tuned_frequency_hz`, `center_frequency_hz`, `band`, `source`, `mode`, `filter_bandwidth_hz`, `squelch_enabled`, `squelch_level_db`, `deemphasis_us`, `stereo`, `rds_enabled`, `iq_sample_rate_hz`, `tuner_gain_db` (null with tuner AGC), `tuner_agc`, `rtl_agc`, `offset_tuning`, `direct_sampling`, `ppm`, `bias_tee`. Changes during the recording are in `events`.

### `signal`

`level_unit`, `level_source`, `snr_unit`, `snr_source`, `level_last`, `level_min/max/mean`, `noise_floor_min/max/mean`, `snr_last`, `snr_min/max/mean`, `samples` (number of measurements, about 4 per second), `signal_losses`, `audio_interruptions`. Statistics cover the time after the start, not the pre-record.

### `station`

`name` (from RDS PS), `memory_name` (saved memory in use), `callsign`, `country`, `language`, `service`, `transmission_type`, `notes`, and `rds` (`pi` as 4 hex digits, `ps`, `pty` as number, `radiotext`, `alternate_frequencies_hz`) or null. The PI and everything else from RDS appear only after three groups in a row carried the same PI, because noise decodes into random single groups.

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

## Example

Sidecar of a 9 minute MP3 recording made on an RG35XX H (30 s of pre-recording configured, 5.66 s available; no station; `rds` was set to null by hand, because the file was recorded before the PI fix and held a code decoded from noise):

```json
{
  "antenna": {
    "length_m": null,
    "model": null,
    "orientation": null,
    "type": null
  },
  "audio": {
    "bitrate_kbps": 128,
    "bits_per_sample": null,
    "channels": 2,
    "clipped_samples": 0,
    "dropped_samples": 0,
    "duration_s": 560.7525,
    "encoder": "libmp3lame",
    "encoder_version": "3.100",
    "flac_level": null,
    "format": "MP3",
    "input_sample_rate_hz": 48000,
    "peak_dbfs": -0.4,
    "preroll_configured_s": 30,
    "preroll_recorded_s": 5.66,
    "rms_dbfs": -14.0,
    "sample_rate_hz": 48000
  },
  "audio_file": "20261226_124411_7.355MHz_WFM.mp3",
  "events": [],
  "events_truncated": false,
  "finalization": {
    "finalized": true,
    "reason": "shutdown",
    "recovered": false
  },
  "frontend": {
    "amplifiers": null,
    "filters": null
  },
  "location": null,
  "manual": {
    "antenna": null,
    "comments": null,
    "equipment": null,
    "locality": null,
    "operator": null,
    "rating": null,
    "sinpo": null,
    "station": null,
    "tags": []
  },
  "metadata_file": "20261226_124411_7.355MHz_WFM.json",
  "part": 1,
  "receiver_hardware": {
    "architecture": "aarch64",
    "board": "anbernic,rg35xx-h",
    "controller_profile": "rg35xxh",
    "device_model": "Anbernic RG35XX H",
    "dongle": {
      "manufacturer": "Realtek",
      "product": "RTL2838UHIDIR",
      "serial": null,
      "tuner": "Fitipower FC0013",
      "usb_id": "0bda:2838"
    },
    "soc": "allwinner,sun50i-h700"
  },
  "recording_id": "32f76ebd-32ef-4d57-bbf3-a44e71cee11a",
  "rf": {
    "band": "NO BAND",
    "bias_tee": false,
    "center_frequency_hz": 7493508,
    "deemphasis_us": 75,
    "direct_sampling": 0,
    "filter_bandwidth_hz": 180000,
    "iq_sample_rate_hz": 1024000,
    "mode": "WFM",
    "offset_tuning": false,
    "ppm": 0,
    "rds_enabled": true,
    "rtl_agc": false,
    "source": "RTL-SDR",
    "squelch_enabled": false,
    "squelch_level_db": null,
    "stereo": true,
    "tuned_frequency_hz": 7355000,
    "tuner_agc": true,
    "tuner_gain_db": null
  },
  "schema": "sdrpp-handheld.recording",
  "schema_version": "1.0",
  "session_id": "f14814e6-cc83-4cb2-82b2-c395bbfa1953",
  "signal": {
    "audio_interruptions": 0,
    "level_last": -41.9,
    "level_max": -39.5,
    "level_mean": -42.9,
    "level_min": -44.9,
    "level_source": "strongest FFT bin inside the filter, uncalibrated",
    "level_unit": "dBFS",
    "noise_floor_max": -52.9,
    "noise_floor_mean": -53.7,
    "noise_floor_min": -54.5,
    "samples": 2082,
    "signal_losses": 0,
    "snr_last": 11.7,
    "snr_max": 14.2,
    "snr_mean": 10.8,
    "snr_min": 8.5,
    "snr_source": "that bin over the mean of the adjacent bins",
    "snr_unit": "dB"
  },
  "size_bytes": 8972928,
  "software": {
    "application": "SDR++ Handheld",
    "git_commit": "r36s-0.7-35-g0a0026d-dirty",
    "kernel": "7.2.0",
    "librtlsdr_version": "2.0.3",
    "os_name": "ROCKNIX",
    "os_version": "20261101",
    "sdrpp_version": "1.1.0",
    "version": "0.9.0-experimental"
  },
  "state": "complete",
  "station": {
    "callsign": null,
    "country": null,
    "language": null,
    "memory_name": null,
    "name": null,
    "notes": null,
    "rds": null,
    "service": null,
    "transmission_type": null
  },
  "time": {
    "duration_s": 560.7525,
    "end_utc": "2026-12-26T17:53:32.824Z",
    "start_utc": "2026-12-26T17:44:11.522Z",
    "utc_offset_minutes": -300
  }
}
```

Its line in `recordings.jsonl`:

```json
{"audio_file":"20261226_124411_7.355MHz_WFM.mp3","duration_s":560.7525,"format":"MP3","frequency_hz":7355000,"metadata_file":"20261226_124411_7.355MHz_WFM.json","mode":"WFM","part":1,"recording_id":"32f76ebd-32ef-4d57-bbf3-a44e71cee11a","schema_version":"1.0","session_id":"f14814e6-cc83-4cb2-82b2-c395bbfa1953","size_bytes":8972928,"start_utc":"2026-12-26T17:44:11.522Z","state":"complete","station":null}
```

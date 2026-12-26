#!/usr/bin/env python3
"""Check a recordings folder, or rebuild its recordings.jsonl index.

Usage: recordings.py check|rebuild <folder>
The format is described in docs/recording-metadata.md.
"""
import json
import os
import sys

SCHEMA = "sdrpp-handheld.recording"
INDEX = "recordings.jsonl"
REQUIRED = ("schema_version", "recording_id", "session_id", "part", "state", "finalization",
            "audio_file", "metadata_file", "size_bytes", "time", "audio", "events")


def sidecars(folder):
    for name in sorted(os.listdir(folder)):
        if not name.endswith(".json"):
            continue
        try:
            with open(os.path.join(folder, name), encoding="utf-8") as file:
                document = json.load(file)
        except (OSError, ValueError) as error:
            yield name, None, str(error)
            continue
        if isinstance(document, dict) and document.get("schema") == SCHEMA:
            yield name, document, ""


def entry(document):
    out = {key: document.get(key) for key in ("schema_version", "recording_id", "session_id", "part",
                                              "audio_file", "metadata_file", "state", "size_bytes")}
    section = lambda name, key: (document.get(name) or {}).get(key)
    out.update(start_utc=section("time", "start_utc"), duration_s=section("time", "duration_s"),
               format=section("audio", "format"), frequency_hz=section("rf", "tuned_frequency_hz"),
               mode=section("rf", "mode"), station=section("station", "name"))
    return out


def rebuild(folder):
    entries = {d.get("recording_id"): entry(d) for _, d, _ in sidecars(folder) if d}
    ordered = sorted(entries.values(), key=lambda e: (e["start_utc"] or "", e["recording_id"] or ""))
    path = os.path.join(folder, INDEX)
    with open(path + ".tmp", "w", encoding="utf-8", newline="\n") as file:
        for item in ordered:
            file.write(json.dumps(item, ensure_ascii=False, separators=(",", ":"), sort_keys=True) + "\n")
    os.replace(path + ".tmp", path)
    print("%d entries written" % len(ordered))
    return 0


def check(folder):
    problems = []
    seen = {}
    finished = set()
    for name, document, error in sidecars(folder):
        if not document:
            problems.append("%s: not valid JSON (%s)" % (name, error))
            continue
        missing = [key for key in REQUIRED if key not in document]
        if missing:
            problems.append("%s: missing %s" % (name, ", ".join(missing)))
            continue
        ident = document["recording_id"]
        if ident in seen:
            problems.append("%s: recording_id repeats %s" % (name, seen[ident]))
        seen[ident] = name
        if document["metadata_file"] != name:
            problems.append("%s: metadata_file is %s" % (name, document["metadata_file"]))
        if document["state"] != "recording":
            finished.add(ident)
        audio = os.path.join(folder, os.path.basename(document["audio_file"]))
        if not os.path.isfile(audio):
            problems.append("%s: audio file missing" % name)
        elif document["state"] == "complete" and os.path.getsize(audio) != document["size_bytes"]:
            problems.append("%s: size_bytes %s, file has %d" % (name, document["size_bytes"], os.path.getsize(audio)))

    indexed = []
    path = os.path.join(folder, INDEX)
    if os.path.isfile(path):
        with open(path, encoding="utf-8", errors="replace") as file:
            for number, line in enumerate(file, 1):
                try:
                    indexed.append(json.loads(line)["recording_id"])
                except (ValueError, KeyError, TypeError):
                    problems.append("%s line %d: not a valid entry" % (INDEX, number))
    for ident in finished - set(indexed):
        problems.append("%s: not in %s" % (seen[ident], INDEX))
    if len(indexed) != len(set(indexed)):
        problems.append("%s: repeated recording_id" % INDEX)

    for problem in problems:
        print(problem)
    print("%d recordings, %d index entries, %d problems" % (len(seen), len(indexed), len(problems)))
    return 1 if problems else 0


if __name__ == "__main__":
    if len(sys.argv) != 3 or sys.argv[1] not in ("check", "rebuild") or not os.path.isdir(sys.argv[2]):
        sys.exit(__doc__)
    sys.exit(check(sys.argv[2]) if sys.argv[1] == "check" else rebuild(sys.argv[2]))

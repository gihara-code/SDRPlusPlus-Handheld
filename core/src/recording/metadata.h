#pragma once

#include <json.hpp>

#include <chrono>
#include <string>

// Files around a recording: names, timestamps, the JSON sidecar, the
// recordings.jsonl index and recovery after an interruption. The schema is
// documented in docs/recording-metadata.md.

namespace recording {

constexpr const char* SCHEMA_NAME = "sdrpp-handheld.recording";
constexpr const char* SCHEMA_VERSION = "1.0";
constexpr const char* INDEX_FILE = "recordings.jsonl";

using TimePoint = std::chrono::system_clock::time_point;

// "2026-12-26T11:30:00.250Z"
std::string isoUtc(TimePoint time);
int utcOffsetMinutes(TimePoint time);
// "20261226_113000", local time.
std::string fileTimestamp(TimePoint time);
// "99.700MHz", "9.650MHz", "7.1234MHz"
std::string frequencyLabel(double hz);
// Keeps letters, digits, '.', '-' and '_' (spaces become '_'): safe on ext4,
// FAT and exFAT.
std::string sanitizeName(const std::string& name);
// A stem with no file of any recording format or JSON in the directory.
std::string uniqueStem(const std::string& directory, const std::string& stem);
// Random UUID, version 4.
std::string makeUuid();
// Maidenhead locator with 6 characters, "" outside the valid range.
std::string maidenhead(double latitude, double longitude);

// Writes to a temporary file and renames it over the target. durable also
// flushes it to the medium.
bool writeAtomic(const std::string& path, const std::string& text, bool durable);

// One index line for a sidecar document.
nlohmann::json indexEntry(const nlohmann::json& document);
bool appendIndex(const std::string& directory, const nlohmann::json& document);
// Writes the index again from every sidecar, one entry per recording_id.
// Returns the number of entries, -1 if it could not be written.
int rebuildIndex(const std::string& directory);
// Marks sidecars left in "recording" state as incomplete, fixing the size
// fields of their WAV files, and rebuilds the index if anything changed or it
// is missing. Call only while nothing is being recorded there. Returns the
// number of recordings recovered.
int recoverInterrupted(const std::string& directory);

}

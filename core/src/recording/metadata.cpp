#include "metadata.h"

#include <algorithm>
#include <cerrno>
#include <cmath>
#include <cstdio>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <map>
#include <random>
#include <sstream>

#ifndef _WIN32
#include <unistd.h>
#endif

namespace fs = std::filesystem;
using nlohmann::json;

namespace recording {

namespace {

std::tm utcTm(std::time_t time) {
    std::tm out = {};
#ifdef _WIN32
    gmtime_s(&out, &time);
#else
    gmtime_r(&time, &out);
#endif
    return out;
}

std::tm localTm(std::time_t time) {
    std::tm out = {};
#ifdef _WIN32
    localtime_s(&out, &time);
#else
    localtime_r(&time, &out);
#endif
    return out;
}

// Sidecars are small; anything large in the folder is not one of ours.
bool readDocument(const fs::path& path, json& document) {
    std::error_code error;
    if (fs::file_size(path, error) > 4 * 1024 * 1024 || error) { return false; }
    std::ifstream file(path);
    if (!file) { return false; }
    document = json::parse(file, nullptr, false);
    return document.is_object() && document.value("schema", json()) == SCHEMA_NAME &&
        document.contains("recording_id") && document["recording_id"].is_string();
}

json at(const json& document, const char* section, const char* key) {
    auto it = document.find(section);
    if (it == document.end() || !it->is_object() || !it->contains(key)) { return nullptr; }
    return (*it)[key];
}

// Sizes of a canonical 44-byte WAV header, from the file length.
bool repairWav(const std::string& path, uint64_t size) {
    if (size < 44) { return false; }
    FILE* file = std::fopen(path.c_str(), "r+b");
    if (!file) { return false; }
    auto put = [&](long offset, uint32_t value) {
        unsigned char bytes[4] = { (unsigned char)value, (unsigned char)(value >> 8), (unsigned char)(value >> 16), (unsigned char)(value >> 24) };
        return !std::fseek(file, offset, SEEK_SET) && std::fwrite(bytes, 1, 4, file) == 4;
    };
    bool ok = put(4, (uint32_t)(size - 8)) && put(40, (uint32_t)(size - 44));
    return !std::fclose(file) && ok;
}

}

std::string isoUtc(TimePoint time) {
    auto millis = std::chrono::duration_cast<std::chrono::milliseconds>(time.time_since_epoch()).count();
    std::tm t = utcTm((std::time_t)(millis / 1000));
    char text[40];
    std::snprintf(text, sizeof(text), "%04d-%02d-%02dT%02d:%02d:%02d.%03dZ", t.tm_year + 1900, t.tm_mon + 1, t.tm_mday,
        t.tm_hour, t.tm_min, t.tm_sec, (int)(millis % 1000));
    return text;
}

int utcOffsetMinutes(TimePoint time) {
    std::time_t now = std::chrono::system_clock::to_time_t(time);
    std::tm utc = utcTm(now);
    std::tm local = localTm(now);
    utc.tm_isdst = local.tm_isdst;
    return (int)std::lround(std::difftime(now, std::mktime(&utc)) / 60.0);
}

std::string fileTimestamp(TimePoint time) {
    std::tm t = localTm(std::chrono::system_clock::to_time_t(time));
    char text[24];
    std::strftime(text, sizeof(text), "%Y%m%d_%H%M%S", &t);
    return text;
}

std::string frequencyLabel(double hz) {
    char text[32];
    std::snprintf(text, sizeof(text), "%.6f", std::llround(hz) / 1e6);
    // Three decimals at least, more only if the tuning uses them.
    std::string label = text;
    while (label.size() > label.find('.') + 4 && label.back() == '0') { label.pop_back(); }
    return label + "MHz";
}

std::string sanitizeName(const std::string& name) {
    std::string out;
    for (char c : name) {
        bool keep = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '.' || c == '-' || c == '_';
        if (keep) { out += c; }
        else if (c == ' ' && !out.empty() && out.back() != '_') { out += '_'; }
    }
    while (!out.empty() && (out.back() == '_' || out.back() == '.')) { out.pop_back(); }
    while (!out.empty() && (out.front() == '.' || out.front() == '-')) { out.erase(0, 1); }
    if (out.size() > 96) { out.resize(96); }
    return out.empty() ? "recording" : out;
}

std::string uniqueStem(const std::string& directory, const std::string& stem) {
    auto taken = [&](const std::string& candidate) {
        for (const char* extension : { ".wav", ".mp3", ".flac", ".json" }) {
            std::error_code error;
            if (fs::exists(fs::path(directory) / (candidate + extension), error)) { return true; }
        }
        return false;
    };
    std::string candidate = stem;
    for (int i = 2; taken(candidate); ++i) { candidate = stem + "_" + std::to_string(i); }
    return candidate;
}

std::string makeUuid() {
    std::random_device random;
    unsigned char bytes[16];
    for (int i = 0; i < 16; i += 4) {
        uint32_t value = random();
        for (int k = 0; k < 4; ++k) { bytes[i + k] = (unsigned char)(value >> (8 * k)); }
    }
    bytes[6] = (bytes[6] & 0x0f) | 0x40;
    bytes[8] = (bytes[8] & 0x3f) | 0x80;
    std::string out;
    for (int i = 0; i < 16; ++i) {
        char hex[3];
        std::snprintf(hex, sizeof(hex), "%02x", bytes[i]);
        out += hex;
        if (i == 3 || i == 5 || i == 7 || i == 9) { out += '-'; }
    }
    return out;
}

std::string maidenhead(double latitude, double longitude) {
    if (!(latitude >= -90.0 && latitude <= 90.0 && longitude >= -180.0 && longitude <= 180.0)) { return ""; }
    double lon = std::min(longitude + 180.0, 359.999999);
    double lat = std::min(latitude + 90.0, 179.999999);
    std::string out;
    out += (char)('A' + (int)(lon / 20.0));
    out += (char)('A' + (int)(lat / 10.0));
    out += (char)('0' + (int)(std::fmod(lon, 20.0) / 2.0));
    out += (char)('0' + (int)std::fmod(lat, 10.0));
    out += (char)('a' + (int)(std::fmod(lon, 2.0) * 12.0));
    out += (char)('a' + (int)(std::fmod(lat, 1.0) * 24.0));
    return out;
}

bool writeAtomic(const std::string& path, const std::string& text, bool durable) {
    std::string temporary = path + ".tmp";
    FILE* file = std::fopen(temporary.c_str(), "wb");
    if (!file) { return false; }
    bool ok = std::fwrite(text.data(), 1, text.size(), file) == text.size() && !std::fflush(file);
#ifndef _WIN32
    if (ok && durable) { ok = !fsync(fileno(file)); }
#endif
    ok = !std::fclose(file) && ok;
    std::error_code error;
    if (ok) { fs::rename(temporary, path, error); }
    if (!ok || error) {
        fs::remove(temporary, error);
        return false;
    }
    return true;
}

json indexEntry(const json& document) {
    json entry;
    for (const char* key : { "schema_version", "recording_id", "session_id", "part", "audio_file", "metadata_file", "state", "size_bytes" }) {
        entry[key] = document.contains(key) ? document[key] : json();
    }
    entry["start_utc"] = at(document, "time", "start_utc");
    entry["duration_s"] = at(document, "time", "duration_s");
    entry["format"] = at(document, "audio", "format");
    entry["frequency_hz"] = at(document, "rf", "tuned_frequency_hz");
    entry["mode"] = at(document, "rf", "mode");
    entry["station"] = at(document, "station", "name");
    return entry;
}

static std::string dumpLine(const json& document) {
    // Invalid bytes (RDS noise) must never stop a recording from closing.
    return document.dump(-1, ' ', false, json::error_handler_t::replace) + "\n";
}

bool appendIndex(const std::string& directory, const json& document) {
    std::string path = (fs::path(directory) / INDEX_FILE).string();
    FILE* file = std::fopen(path.c_str(), "a+b");
    if (!file) { return false; }
    // A line cut short by a power loss must not swallow the next one.
    bool cut = !std::fseek(file, -1, SEEK_END) && std::fgetc(file) != '\n';
    std::fseek(file, 0, SEEK_END);
    std::string line = (cut ? "\n" : "") + dumpLine(indexEntry(document));
    bool ok = std::fwrite(line.data(), 1, line.size(), file) == line.size() && !std::fflush(file);
#ifndef _WIN32
    if (ok) { ok = !fsync(fileno(file)); }
#endif
    return !std::fclose(file) && ok;
}

int rebuildIndex(const std::string& directory) {
    // Ordered by start time, then id: the same folder gives the same file.
    std::map<std::pair<std::string, std::string>, json> entries;
    std::error_code error;
    for (fs::directory_iterator it(directory, error), end; !error && it != end; it.increment(error)) {
        if (it->path().extension() != ".json") { continue; }
        json document;
        if (!readDocument(it->path(), document)) { continue; }
        json entry = indexEntry(document);
        std::string start = entry["start_utc"].is_string() ? entry["start_utc"].get<std::string>() : "";
        entries[{ start, document["recording_id"] }] = entry;
    }
    if (error) { return -1; }
    std::string text;
    for (const auto& [key, entry] : entries) { text += dumpLine(entry); }
    return writeAtomic((fs::path(directory) / INDEX_FILE).string(), text, true) ? (int)entries.size() : -1;
}

int recoverInterrupted(const std::string& directory) {
    int recovered = 0;
    int documents = 0;
    std::error_code error;
    for (fs::directory_iterator it(directory, error), end; !error && it != end; it.increment(error)) {
        if (it->path().extension() != ".json") { continue; }
        json document;
        if (!readDocument(it->path(), document)) { continue; }
        ++documents;
        if (document.value("state", json()) != "recording") { continue; }
        document["state"] = "incomplete";
        document["finalization"] = { { "reason", "interrupted" }, { "finalized", false }, { "recovered", true } };
        if (document.contains("audio_file") && document["audio_file"].is_string()) {
            std::string name = document["audio_file"];
            fs::path audio = fs::path(directory) / fs::path(name).filename();
            std::error_code missing;
            uint64_t size = fs::file_size(audio, missing);
            document["size_bytes"] = missing ? json() : json(size);
            if (!missing && audio.extension() == ".wav" && repairWav(audio.string(), size)) {
                // The samples on disk are exact, unlike the last periodic update.
                json rate = at(document, "audio", "sample_rate_hz");
                json channels = at(document, "audio", "channels");
                if (rate.is_number() && channels.is_number() && rate.get<double>() > 0 && channels.get<int>() > 0) {
                    double seconds = (double)(size - 44) / (2.0 * channels.get<int>() * rate.get<double>());
                    if (document["time"].is_object()) { document["time"]["duration_s"] = seconds; }
                    document["audio"]["duration_s"] = seconds;
                }
            }
        }
        if (writeAtomic(it->path().string(), document.dump(2, ' ', false, json::error_handler_t::replace) + "\n", true)) { ++recovered; }
    }
    // A missing or short index (power lost between the sidecar and its line).
    std::ifstream index(fs::path(directory) / INDEX_FILE);
    std::string line;
    int lines = 0;
    while (std::getline(index, line)) { ++lines; }
    if (recovered || lines < documents) { rebuildIndex(directory); }
    return recovered;
}

}

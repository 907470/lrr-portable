// SPDX-License-Identifier: LGPL-3.0-or-later
/* The asset report: see asset_report.h. Only reads folders and logs. */
#include "library/asset_report.h"

#include <SDL3/SDL.h>

#include <algorithm>
#include <map>
#include <mutex>
#include <cstring>
#include <set>
#include <string>
#include <vector>

namespace {

#define LRR_ASSET_LOG(...) SDL_Log("[assets] " __VA_ARGS__)

std::string Lower(std::string text)
{
    std::transform(text.begin(), text.end(), text.begin(), [](unsigned char c) { return (char)SDL_tolower(c); });
    return text;
}

std::string Join(const std::string& dir, const std::string& name)
{
    if (dir.empty() || dir == ".") return name;
    if (dir.back() == '/' || dir.back() == '\\') return dir + name;
    return dir + "/" + name;
}

struct Names {
    std::vector<std::string> entries;
};

SDL_EnumerationResult SDLCALL CollectNames(void* userdata, const char* dirname, const char* fname)
{
    (void)dirname;
    static_cast<Names*>(userdata)->entries.push_back(fname);
    return SDL_ENUM_CONTINUE;
}

/* The entries of dir, sorted; empty when it cannot be read. */
std::vector<std::string> List(const std::string& dir)
{
    Names names;
    SDL_EnumerateDirectory(dir.empty() ? "." : dir.c_str(), CollectNames, &names);
    std::sort(names.entries.begin(), names.entries.end());
    return names.entries;
}

/* The name of an entry of dir that matches want without case, or "". */
std::string FindNoCase(const std::string& dir, const char* want)
{
    const std::string wanted = Lower(want);
    for (const std::string& entry : List(dir)) {
        if (Lower(entry) == wanted) return entry;
    }
    return std::string();
}

bool IsDirectory(const std::string& path)
{
    SDL_PathInfo info;
    return SDL_GetPathInfo(path.c_str(), &info) && info.type == SDL_PATHTYPE_DIRECTORY;
}

bool IsFile(const std::string& path)
{
    SDL_PathInfo info;
    return SDL_GetPathInfo(path.c_str(), &info) && info.type == SDL_PATHTYPE_FILE;
}

struct Tally {
    int files = 0;
    std::map<std::string, int> byExtension;
};

/* Counts the files under dir by extension. Deep enough for Pak Tool's layout,
 * and bounded so a loop of links cannot run away. */
void Count(const std::string& dir, int depth, Tally& tally)
{
    if (depth > 12) return;
    for (const std::string& entry : List(dir)) {
        const std::string path = Join(dir, entry);
        if (IsDirectory(path)) {
            Count(path, depth + 1, tally);
            continue;
        }
        tally.files++;
        const size_t dot = entry.rfind('.');
        tally.byExtension[dot == std::string::npos ? "(none)" : Lower(entry.substr(dot + 1))]++;
    }
}

std::string Describe(const Tally& tally)
{
    std::vector<std::pair<int, std::string>> order;
    for (const auto& item : tally.byExtension) order.push_back({ item.second, item.first });
    std::sort(order.begin(), order.end(), [](const auto& a, const auto& b) { return a.first > b.first; });
    std::string text;
    for (size_t i = 0; i < order.size() && i < 5; i++) {
        if (i) text += ", ";
        text += order[i].second + " " + std::to_string(order[i].first);
    }
    if (order.size() > 5) text += ", ...";
    return text;
}

/* One MM folder (where Pak Tool unpacks): its sub-folders and their files. */
void ReportMM(const std::string& where, const std::string& dir)
{
    const std::vector<std::string> entries = List(dir);
    if (entries.empty()) {
        LRR_ASSET_LOG("%s: empty", where.c_str());
        return;
    }
    int folders = 0;
    for (const std::string& entry : entries) {
        if (IsDirectory(Join(dir, entry))) folders++;
    }
    LRR_ASSET_LOG("%s: found, %d folders", where.c_str(), folders);
    for (const std::string& entry : entries) {
        const std::string path = Join(dir, entry);
        if (!IsDirectory(path)) {
            LRR_ASSET_LOG("  %s/%s (file)", where.c_str(), entry.c_str());
            continue;
        }
        Tally tally;
        Count(path, 0, tally);
        LRR_ASSET_LOG("  %s/%s: %d files (%s)", where.c_str(), entry.c_str(), tally.files, Describe(tally).c_str());
    }
}

void ReportMusic(const std::string& base)
{
    const std::string music = FindNoCase(base, "Music");
    if (music.empty() || !IsDirectory(Join(base, music))) {
        LRR_ASSET_LOG("Music: not found in %s (CD audio needs Music/Track01.ogg, Track02.ogg ...)",
                      base.empty() ? "." : base.c_str());
        return;
    }
    const std::string dir = Join(base, music);
    std::vector<std::string> tracks;
    for (const std::string& entry : List(dir)) {
        const std::string lower = Lower(entry);
        if (lower.rfind("track", 0) == 0) tracks.push_back(entry);
    }
    if (tracks.empty()) {
        LRR_ASSET_LOG("Music: %s found but holds no TrackNN files", dir.c_str());
        return;
    }
    LRR_ASSET_LOG("Music: %s, %d tracks (%s ... %s)", dir.c_str(), (int)tracks.size(), tracks.front().c_str(),
                  tracks.back().c_str());
}

/* Manic Miners' music: the audio files anywhere under MM/sound/Music, which
 * play when there are no Music/TrackNN files (audio_sdl.cpp). */
void ReportMMMusic()
{
    for (const char* root : { ".", "Data" }) {
        std::string dir = root;
        if (strcmp(root, ".") != 0) {
            dir = FindNoCase(".", root);
            if (dir.empty()) continue;
        }
        bool found = true;
        for (const char* part : { "MM", "sound", "Music" }) {
            const std::string entry = FindNoCase(dir, part);
            if (entry.empty()) {
                found = false;
                break;
            }
            dir = Join(dir, entry);
        }
        if (!found || !IsDirectory(dir)) continue;
        Tally tally;
        Count(dir, 0, tally);
        int audio = 0;
        for (const char* extension : { "ogg", "flac", "mp3", "wav" }) {
            const auto it = tally.byExtension.find(extension);
            if (it != tally.byExtension.end()) audio += it->second;
        }
        const bool playlist = !FindNoCase(dir, "playlist.txt").empty();
        LRR_ASSET_LOG("%s/sound/Music (Manic Miners music): %d audio files in %d files%s; plays when no Music/TrackNN "
                      "files exist",
                      dir.substr(0, dir.size() - 12).c_str(), audio, tally.files,
                      playlist ? ", playlist.txt narrows it" : "");
        return;
    }
    LRR_ASSET_LOG("MM/sound/Music: not found (Manic Miners music is any audio file under it)");
}

std::mutex s_mutex;
std::set<std::string> s_seen;

} // namespace

extern "C" void asset_report_startup(const char* gameFolder)
{
    char* cwd = SDL_GetCurrentDirectory();
    LRR_ASSET_LOG("game folder: %s", gameFolder && gameFolder[0] ? gameFolder : "(not set)");
    LRR_ASSET_LOG("working folder: %s (the game's relative paths start here)", cwd ? cwd : "(unknown)");
    SDL_free(cwd);

    /* The game's own data. */
    for (const char* wad : { "LegoRR0.wad", "LegoRR1.wad" }) {
        const std::string found = FindNoCase(".", wad);
        LRR_ASSET_LOG("%s: %s", wad, found.empty() ? "not found" : "found");
    }
    const std::string data = FindNoCase(".", "Data");
    LRR_ASSET_LOG("Data folder: %s", data.empty() ? "not found" : "found");

    ReportMusic(".");
    ReportMMMusic();

    /* MM, where Pak Tool unpacks: the port looks in MM and in Data/MM. */
    bool anyMM = false;
    const std::string mm = FindNoCase(".", "MM");
    if (!mm.empty() && IsDirectory(mm)) {
        ReportMM("MM", mm);
        anyMM = true;
    }
    if (!data.empty()) {
        const std::string dataMM = FindNoCase(data, "MM");
        if (!dataMM.empty() && IsDirectory(Join(data, dataMM))) {
            ReportMM("Data/MM", Join(data, dataMM));
            anyMM = true;
        }
    }
    if (!anyMM) {
        LRR_ASSET_LOG("MM: not found in . or Data (Manic Miners fonts, movies and icons will not load; drop the "
                      "folder Pak Tool made next to the game's Data folder)");
    }

    /* The files the port asks for first, by name. */
    for (const char* file : { "MM/fonts/CourierPrime-Bold.ttf", "Data/MM/fonts/CourierPrime-Bold.ttf" }) {
        LRR_ASSET_LOG("font file %s: %s", file, IsFile(file) ? "present" : "absent");
    }
}

extern "C" void asset_report_note(const char* kind, const char* requested, const char* found, const char* looked)
{
    if (!kind || !requested) return;
    const std::string key = std::string(kind) + "|" + requested;
    {
        std::lock_guard<std::mutex> lock(s_mutex);
        if (!s_seen.insert(key).second) return;
    }
    if (found) {
        LRR_ASSET_LOG("%s %s -> using %s", kind, requested, found);
    } else {
        LRR_ASSET_LOG("%s %s -> no replacement%s%s", kind, requested, looked ? ", looked: " : "", looked ? looked : "");
    }
}

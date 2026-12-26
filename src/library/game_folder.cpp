// SPDX-License-Identifier: LGPL-3.0-or-later
#include "library/game_folder.h"

#include <SDL3/SDL.h>

#include <stdlib.h>
#include <string.h>

#include <string>
#include <vector>

namespace {

std::string s_folder = ".";

SDL_EnumerationResult SDLCALL CollectNames(void* userdata, const char* dirname, const char* fname)
{
    (void)dirname;
    static_cast<std::vector<std::string>*>(userdata)->push_back(fname);
    return SDL_ENUM_CONTINUE;
}

/* The entry of dir that matches name without case, or "". */
std::string FindNoCase(const std::string& dir, const std::string& name)
{
    std::vector<std::string> names;
    SDL_EnumerateDirectory(dir.c_str(), CollectNames, &names);
    for (const std::string& entry : names) {
        if (SDL_strcasecmp(entry.c_str(), name.c_str()) == 0) return entry;
    }
    return std::string();
}

} // namespace

extern "C" void game_folder_set(const char* path)
{
    s_folder = (path && path[0]) ? path : ".";
}

extern "C" const char* game_folder_get(void)
{
    return s_folder.c_str();
}

extern "C" void* game_folder_load(const char* relative, unsigned int* size)
{
    if (!relative || !size) return NULL;
    std::string path = s_folder;
    const std::string rest = relative;
    size_t start = 0;
    while (start < rest.size()) {
        size_t end = rest.find_first_of("/\\", start);
        if (end == std::string::npos) end = rest.size();
        const std::string part = rest.substr(start, end - start);
        start = end + 1;
        if (part.empty() || part == ".") continue;
        const std::string entry = FindNoCase(path, part);
        if (entry.empty()) return NULL;
        path += (path.back() == '/' ? "" : "/") + entry;
    }
    SDL_PathInfo info;
    if (!SDL_GetPathInfo(path.c_str(), &info) || info.type != SDL_PATHTYPE_FILE) return NULL;

    size_t length = 0;
    void* data = SDL_LoadFile(path.c_str(), &length);
    if (!data) return NULL;
    /* A malloc'd copy, as the game's loader gives: SDL's may differ. */
    void* copy = malloc(length ? length : 1);
    if (copy) {
        memcpy(copy, data, length);
        *size = (unsigned int)length;
    }
    SDL_free(data);
    return copy;
}

// SPDX-License-Identifier: LGPL-3.0-or-later
/* Mods: see mods.h. */
#include "mods.h"

#include <SDL3/SDL.h>

#include <algorithm>
#include <cctype>
#include <cstring>

namespace {

std::string g_active;

std::string lower(std::string s)
{
    for (char& c : s) c = (char)std::tolower((unsigned char)c);
    return s;
}

bool valid_name(const std::string& n)
{
    return !n.empty() && n != "." && n.find("..") == std::string::npos && n.find('/') == std::string::npos &&
           n.find('\\') == std::string::npos;
}

std::string join(const std::string& a, const std::string& b)
{
    if (a.empty() || a.back() == '/') return a + b;
    return a + "/" + b;
}

struct Names {
    std::vector<std::string> names;
};

SDL_EnumerationResult collect(void* user, const char*, const char* name)
{
    static_cast<Names*>(user)->names.push_back(name);
    return SDL_ENUM_CONTINUE;
}

std::vector<std::string> list(const std::string& dir)
{
    Names n;
    SDL_EnumerateDirectory(dir.c_str(), collect, &n);
    return n.names;
}

bool is_dir(const std::string& path)
{
    SDL_PathInfo info;
    return SDL_GetPathInfo(path.c_str(), &info) && info.type == SDL_PATHTYPE_DIRECTORY;
}

bool holds_wad(const std::string& dir)
{
    for (const std::string& f : list(dir)) {
        std::string l = lower(f);
        if (l.size() > 4 && l.compare(l.size() - 4, 4, ".wad") == 0) return true;
    }
    return false;
}

} // namespace

std::vector<std::string> mods_scan(const std::string& gameFolder)
{
    std::vector<std::string> found;
    const std::string root = join(gameFolder, "Mods");
    for (const std::string& n : list(root)) {
        if (valid_name(n) && is_dir(join(root, n)) && holds_wad(join(root, n))) found.push_back(n);
    }
    std::sort(found.begin(), found.end(), [](const std::string& a, const std::string& b) { return lower(a) < lower(b); });
    return found;
}

std::string mods_last(const std::string& gameFolder, const std::vector<std::string>& mods)
{
    size_t size = 0;
    void* data = SDL_LoadFile(join(join(gameFolder, "Mods"), "last.txt").c_str(), &size);
    if (!data) return "";
    std::string name((const char*)data, size);
    SDL_free(data);
    while (!name.empty() && (name.back() == '\n' || name.back() == '\r' || name.back() == ' ')) name.pop_back();
    return std::find(mods.begin(), mods.end(), name) != mods.end() ? name : "";
}

void mods_remember(const std::string& gameFolder, const std::string& mod)
{
    SDL_SaveFile(join(join(gameFolder, "Mods"), "last.txt").c_str(), mod.c_str(), mod.size());
}

extern "C" void mods_set_active(const char* name)
{
    std::string n = name ? name : "";
    g_active = valid_name(n) ? n : "";
}

extern "C" const char* mods_active(void)
{
    return g_active.c_str();
}

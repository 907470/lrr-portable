// SPDX-License-Identifier: LGPL-3.0-or-later
/* iOS configuration defaults. Adapted from isle-portable's
 * ISLE/ios/config.cpp (LGPL-3.0). config.cpp applies them on every launch
 * as well: iOS moves the app's data container on each update, so a stored
 * absolute path goes stale. */
#include "platform/native/ios/config.h"

#include "platform/native/config.h"

#include <SDL3/SDL_filesystem.h>
#include <SDL3/SDL_log.h>
#include <SDL3/SDL_stdinc.h>
#include <iniparser.h>

#include <string>
#include <vector>

namespace {

/* A save slot's file: <number>.sav, <number>.osf or <number>.dat. */
bool IsSaveFileName(const char* name)
{
    const char* dot = SDL_strrchr(name, '.');
    if (dot == NULL || dot == name) return false;
    for (const char* c = name; c < dot; c++) {
        if (*c < '0' || *c > '9') return false;
    }
    return SDL_strcasecmp(dot, ".sav") == 0 || SDL_strcasecmp(dot, ".osf") == 0 || SDL_strcasecmp(dot, ".dat") == 0;
}

SDL_EnumerationResult SDLCALL CollectNames(void* userdata, const char* dirname, const char* fname)
{
    (void)dirname;
    static_cast<std::vector<std::string>*>(userdata)->push_back(fname);
    return SDL_ENUM_CONTINUE;
}

/* Saves made before they had a folder of their own are in Documents itself:
 * moves them into `saves`, leaving any that is already there. */
void MoveOldSaves(const std::string& documents, const std::string& saves)
{
    std::vector<std::string> names;
    SDL_EnumerateDirectory(documents.c_str(), CollectNames, &names);
    for (const std::string& name : names) {
        if (!IsSaveFileName(name.c_str())) continue;
        const std::string from = documents + name;
        const std::string to = saves + name;
        SDL_PathInfo info;
        if (!SDL_GetPathInfo(from.c_str(), &info) || info.type != SDL_PATHTYPE_FILE) continue;
        if (SDL_GetPathInfo(to.c_str(), &info)) {
            SDL_Log("Saves: %s is already in the Saves folder; the copy in Documents stays", name.c_str());
            continue;
        }
        if (SDL_RenamePath(from.c_str(), to.c_str())) {
            SDL_Log("Saves: moved %s into the Saves folder", name.c_str());
        } else {
            SDL_Log("Saves: could not move %s: %s", name.c_str(), SDL_GetError());
        }
    }
}

} // namespace

void IOS_SetupDefaultConfigOverrides(dictionary* p_dictionary)
{
    SDL_Log("Overriding default config for iOS");

    // The Documents folder: the user can reach it through the Files app and
    // file sharing, and it is backed up with the device. The saves have a
    // folder of their own in it, Documents/Saves, apart from the game's files;
    // saves from before that are moved into it.
    const char* documentsFolder = SDL_GetUserFolder(SDL_FOLDER_DOCUMENTS);
    std::string documents = documentsFolder != NULL ? documentsFolder : "";
    if (!documents.empty() && documents.back() != '/') documents += '/';
    const std::string saves = documents + "Saves/";
    if (!documents.empty() && SDL_CreateDirectory(saves.c_str())) {
        MoveOldSaves(documents, saves);
        iniparser_set(p_dictionary, LRR_CONFIG_SAVEPATH, saves.c_str());
    } else {
        iniparser_set(p_dictionary, LRR_CONFIG_SAVEPATH, documentsFolder);
    }
    // The game data, which the user copies there the same way.
    iniparser_set(p_dictionary, LRR_CONFIG_DISKPATH, SDL_GetUserFolder(SDL_FOLDER_DOCUMENTS));
    // Full screen: an iOS window always fills the screen, and only the
    // full-screen display mode gives miniwin the game's mode (640x480,
    // widened to the screen's aspect) to fit in it. In the windowed mode the
    // display takes the window's size, 852x393 on an iPhone 14 Pro, and the
    // game's 640x480 picture is drawn at its own size in the corner and cut
    // off at the screen's edges.
    iniparser_set(p_dictionary, LRR_CONFIG_FULLSCREEN, "true");
}

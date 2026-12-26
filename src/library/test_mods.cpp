// SPDX-License-Identifier: LGPL-3.0-or-later
/* Mods (mods.h): which folders count, the remembered choice, and the active
 * name's checks. */
#include "library/mods.h"

#include <SDL3/SDL.h>

#include <stdio.h>
#include <string.h>

static int failures = 0;
#define CHECK(cond, msg)                              \
    do {                                              \
        if (!(cond)) {                                \
            printf("FAIL: %s\n", msg);                \
            failures++;                               \
        }                                             \
    } while (0)

int main()
{
    CHECK(strcmp(mods_active(), "") == 0, "no mod is active at first");
    mods_set_active("Baz");
    CHECK(strcmp(mods_active(), "Baz") == 0, "a name is kept");
    mods_set_active("..\\x");
    CHECK(strcmp(mods_active(), "") == 0, "a name with .. or a slash is refused");
    mods_set_active("a/b");
    CHECK(strcmp(mods_active(), "") == 0, "a name with a slash is refused");
    mods_set_active(NULL);
    CHECK(strcmp(mods_active(), "") == 0, "NULL clears it");

    const std::string root = "mods_test_" + std::to_string((unsigned)SDL_GetCurrentThreadID());
    CHECK(mods_scan(root).empty(), "no Mods folder: no mods");
    const char payload[] = "WWAD";
    CHECK(SDL_CreateDirectory((root + "/Mods/Baz's Mod").c_str()), "make a mod folder");
    CHECK(SDL_SaveFile((root + "/Mods/Baz's Mod/LegoRR0.WAD").c_str(), payload, 4), "its wad");
    CHECK(SDL_CreateDirectory((root + "/Mods/alpha").c_str()), "make another");
    CHECK(SDL_SaveFile((root + "/Mods/alpha/legorr1.wad").c_str(), payload, 4), "its wad");
    CHECK(SDL_CreateDirectory((root + "/Mods/empty").c_str()), "a folder with no wad");
    CHECK(SDL_SaveFile((root + "/Mods/empty/readme.txt").c_str(), payload, 4), "a text file");
    CHECK(SDL_SaveFile((root + "/Mods/loose.wad").c_str(), payload, 4), "a wad that is not in a folder");

    std::vector<std::string> mods = mods_scan(root);
    CHECK(mods.size() == 2 && mods[0] == "alpha" && mods[1] == "Baz's Mod", "folders with a wad, sorted without case");

    CHECK(mods_last(root, mods).empty(), "nothing remembered yet");
    mods_remember(root, "Baz's Mod");
    CHECK(mods_last(root, mods) == "Baz's Mod", "the choice is remembered");
    mods_remember(root, "gone");
    CHECK(mods_last(root, mods).empty(), "a mod that is gone is not offered");
    mods_remember(root, "");
    CHECK(mods_last(root, mods).empty(), "the original game is remembered as none");

    SDL_RemovePath((root + "/Mods/Baz's Mod/LegoRR0.WAD").c_str());
    SDL_RemovePath((root + "/Mods/Baz's Mod").c_str());
    SDL_RemovePath((root + "/Mods/alpha/legorr1.wad").c_str());
    SDL_RemovePath((root + "/Mods/alpha").c_str());
    SDL_RemovePath((root + "/Mods/empty/readme.txt").c_str());
    SDL_RemovePath((root + "/Mods/empty").c_str());
    SDL_RemovePath((root + "/Mods/loose.wad").c_str());
    SDL_RemovePath((root + "/Mods/last.txt").c_str());
    SDL_RemovePath((root + "/Mods").c_str());
    SDL_RemovePath(root.c_str());

    if (failures == 0) printf("mods: all checks passed\n");
    return failures ? 1 : 0;
}

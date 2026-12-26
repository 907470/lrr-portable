// SPDX-License-Identifier: LGPL-3.0-or-later
/* The game folder (game_folder.h): case-blind, either-slash loads of a file
 * under it. */
#include "library/game_folder.h"

#include <SDL3/SDL.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <string>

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
    CHECK(strcmp(game_folder_get(), ".") == 0, "unset, the game folder is the working directory");

    const std::string root = "game_folder_test_" + std::to_string((unsigned)SDL_GetCurrentThreadID());
    const std::string file = root + "/Documents/mm/FONTS/CourierPrime-bold.TTF";
    CHECK(SDL_CreateDirectory((root + "/Documents/mm/FONTS").c_str()), "make the fixture folders");
    const char payload[] = "not really a font";
    CHECK(SDL_SaveFile(file.c_str(), payload, sizeof(payload)), "write the fixture file");

    game_folder_set((root + "/Documents").c_str());
    CHECK(strcmp(game_folder_get(), (root + "/Documents").c_str()) == 0, "the folder is what was set");

    unsigned int size = 0;
    void* data = game_folder_load("MM\\fonts\\CourierPrime-Bold.ttf", &size);
    CHECK(data != NULL && size == sizeof(payload) && memcmp(data, payload, size) == 0,
          "a file is found without case, with backslashes");
    free(data);

    data = game_folder_load("MM/fonts/CourierPrime-Bold.ttf", &size);
    CHECK(data != NULL, "and with forward slashes");
    free(data);

    CHECK(game_folder_load("MM/fonts/missing.ttf", &size) == NULL, "a missing file is NULL");
    CHECK(game_folder_load("MM/fonts", &size) == NULL, "a folder is not a file");
    CHECK(game_folder_load(NULL, &size) == NULL && game_folder_load("MM", NULL) == NULL, "bad arguments are NULL");

    game_folder_set(NULL);
    CHECK(strcmp(game_folder_get(), ".") == 0, "NULL resets the folder");

    SDL_RemovePath(file.c_str());
    SDL_RemovePath((root + "/Documents/mm/FONTS").c_str());
    SDL_RemovePath((root + "/Documents/mm").c_str());
    SDL_RemovePath((root + "/Documents").c_str());
    SDL_RemovePath(root.c_str());

    if (failures == 0) printf("game_folder: all checks passed\n");
    return failures ? 1 : 0;
}

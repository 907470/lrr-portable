// SPDX-License-Identifier: LGPL-3.0-or-later
#include "library/game_folder.h"

#include <string>

namespace {
std::string s_folder = ".";
}

extern "C" void game_folder_set(const char* path)
{
    s_folder = (path && path[0]) ? path : ".";
}

extern "C" const char* game_folder_get(void)
{
    return s_folder.c_str();
}

// SPDX-License-Identifier: LGPL-3.0-or-later
/* Mods ([library:filesystem], [divergence:mods]): game versions that replace
 * the game's WADs, such as Baz's Mod.
 *
 * A mod is a folder under <game folder>/Mods that holds WAD files named like
 * the game's own (LegoRR0.wad, LegoRR1.wad). The chosen mod's WADs are mounted
 * after the game's, so a file the mod holds wins and every other file comes
 * from the game as it was. Without a chosen mod nothing changes. */
#ifndef LEGORRR_LIBRARY_MODS_H
#define LEGORRR_LIBRARY_MODS_H

#ifdef __cplusplus
#include <string>
#include <vector>

/* The mods under `gameFolder`/Mods: the folders that hold at least one .wad
 * file, sorted without case. Empty when there is no Mods folder. */
std::vector<std::string> mods_scan(const std::string& gameFolder);

/* The mod chosen last time (Mods/last.txt), or "" for the original game or
 * when it is no longer there. */
std::string mods_last(const std::string& gameFolder, const std::vector<std::string>& mods);

/* Remembers the choice ("" for the original game). */
void mods_remember(const std::string& gameFolder, const std::string& mod);

#endif

#include "library/mods_active.h"

#endif /* LEGORRR_LIBRARY_MODS_H */

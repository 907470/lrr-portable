// SPDX-License-Identifier: LGPL-3.0-or-later
/* The launcher shown before the game loads, when the game folder has mods
 * (library/mods.h): one big button for the original game and one for each
 * mod. [divergence:mods] */
#ifndef LEGORRR_PLATFORM_NATIVE_IOS_LAUNCHER_H
#define LEGORRR_PLATFORM_NATIVE_IOS_LAUNCHER_H

#include <string>
#include <vector>

/* Shows the choice and waits. `last` is the entry to mark ("" is the original
 * game). On a choice returns true with the mod's name in *chosen ("" for the
 * original game); false means the player quit. The window is gone when it
 * returns. */
bool IOS_RunLauncher(const std::vector<std::string>& mods, const std::string& last, std::string* chosen);

#endif /* LEGORRR_PLATFORM_NATIVE_IOS_LAUNCHER_H */

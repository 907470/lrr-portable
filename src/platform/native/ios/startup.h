// SPDX-License-Identifier: LGPL-3.0-or-later
/* iOS start-up help (startup.mm): a log file the Files app can show, and a
 * check that the game's data is in the app's folder, with a folder picker to
 * copy it there. The original game, started without its data, looks for a
 * "data missing" message in the Windows registry and exits without a word
 * (gods98/files.c); on an iPhone that looks like an app that does nothing. */
#ifndef LEGORRR_PLATFORM_NATIVE_IOS_STARTUP_H
#define LEGORRR_PLATFORM_NATIVE_IOS_STARTUP_H

/* Copies SDL's log into LegoRR.log in the Documents folder (replaced on each
 * launch), as well as to the system log. Call it right after SDL_Init. */
void IOS_StartLogFile(void);

/* True when the game's data (LegoRR0.wad or the Data folder) is in
 * diskPath, or has been copied there. Otherwise tells the player what is
 * missing and offers to pick the folder that holds it; false means the
 * player chose to quit. */
bool IOS_EnsureGameFiles(const char* diskPath);

#endif /* LEGORRR_PLATFORM_NATIVE_IOS_STARTUP_H */

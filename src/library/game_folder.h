// SPDX-License-Identifier: LGPL-3.0-or-later
/* The game's folder, for the library code that looks for files itself
 * ([library:filesystem]): the CD music and the asset report. The game's own
 * file layer finds its data through files_native_disk_path (gods98), which on
 * iOS is the app's Documents folder, not the working directory (the app
 * bundle, read-only). entry.cpp sets this to the same folder, once the
 * configuration has been read. Unset, it is "." (the working directory). */
#ifndef LEGORRR_LIBRARY_GAME_FOLDER_H
#define LEGORRR_LIBRARY_GAME_FOLDER_H

#ifdef __cplusplus
extern "C" {
#endif

/* NULL or "" resets it to ".". */
void game_folder_set(const char* path);
/* Never NULL or empty. */
const char* game_folder_get(void);

#ifdef __cplusplus
}
#endif

#endif /* LEGORRR_LIBRARY_GAME_FOLDER_H */

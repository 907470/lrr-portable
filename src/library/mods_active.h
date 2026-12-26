// SPDX-License-Identifier: LGPL-3.0-or-later
/* The chosen mod (mods.h), for the C units that mount WADs. [divergence:mods] */
#ifndef LEGORRR_LIBRARY_MODS_ACTIVE_H
#define LEGORRR_LIBRARY_MODS_ACTIVE_H

#ifdef __cplusplus
extern "C" {
#endif

/* Chooses the mod whose WADs file_initialise mounts. NULL or "" chooses none.
 * A name with a slash or ".." is refused (none). */
void mods_set_active(const char* name);
/* The chosen mod, or "" for none. Never NULL. */
const char* mods_active(void);

#ifdef __cplusplus
}
#endif

#endif /* LEGORRR_LIBRARY_MODS_ACTIVE_H */

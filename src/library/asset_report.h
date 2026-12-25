// SPDX-License-Identifier: LGPL-3.0-or-later
/* The asset report ([library:filesystem], a debugging aid): says in the log
 * (SDL's log, which the iOS app copies into LegoRR.log in the Files app)
 * which folders the port looks in, and which of the files Pak Tool unpacks
 * into MM it actually used.
 *
 * asset_report_startup lists, once at launch, the game's folder, the data
 * (the WADs and the Data folder), the Music folder (the CD tracks, which the
 * port plays from Music/TrackNN) and the MM folder, with the number of files
 * in each of its sub-folders by type. asset_report_note then records, once
 * per name, each lookup of a replacement asset: what the game asked for and
 * what it found, or that it found nothing and where it looked. */
#ifndef LEGORRR_LIBRARY_ASSET_REPORT_H
#define LEGORRR_LIBRARY_ASSET_REPORT_H

#ifdef __cplusplus
extern "C" {
#endif

/* Logs the folder report. `gameFolder` is the game's folder as the port has
 * it (may be NULL). Does nothing but log: it creates and changes nothing. */
void asset_report_startup(const char* gameFolder);

/* Logs one lookup, the first time `requested` is seen for this `kind`
 * ("movie", "font", ...). `found` is the path that was used, or NULL when
 * there is no replacement; `looked` says where it looked (may be NULL). */
void asset_report_note(const char* kind, const char* requested, const char* found, const char* looked);

#ifdef __cplusplus
}
#endif

#endif /* LEGORRR_LIBRARY_ASSET_REPORT_H */

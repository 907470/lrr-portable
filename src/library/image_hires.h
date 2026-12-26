// SPDX-License-Identifier: LGPL-3.0-or-later
/* [divergence:sharp-text] A finer copy of an image, kept beside it.
 *
 * An Image keeps the size the game knows it by. For art that has a finer
 * version (the text sheets), the finer surface is stored here, keyed by the
 * Image, with how many times larger it is. images_unit.c draws from it when
 * it exists, with the source rectangle scaled to match. The surface is held
 * as an opaque pointer; images_unit.c owns and releases it. */
#ifndef LEGORRR_LIBRARY_IMAGE_HIRES_H
#define LEGORRR_LIBRARY_IMAGE_HIRES_H

#ifdef __cplusplus
extern "C" {
#endif

/* Remembers `surface` (`scale` times the image's size) for `image`, replacing any earlier one. */
void image_hires_attach(const void* image, void* surface, int scale);

/* The finer surface for `image`, or NULL; its scale in *scale. */
void* image_hires_get(const void* image, int* scale);

/* Forgets the finer surface for `image` and returns it (NULL if none), for its owner to release. */
void* image_hires_take(const void* image);

#ifdef __cplusplus
}
#endif

#endif /* LEGORRR_LIBRARY_IMAGE_HIRES_H */

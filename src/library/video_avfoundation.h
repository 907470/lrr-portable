// SPDX-License-Identifier: LGPL-3.0-or-later
/* The iOS video backend: AVFoundation decodes MP4 (H.264 and AAC), which
 * the minimal FFmpeg build does not carry. video_ffmpeg.cpp routes a file
 * with an .mp4, .m4v or .mov name here; every other file goes to FFmpeg.
 * The calls mirror video_ffmpeg.h, one for one, and the audio track goes
 * to an SDL3 audio stream like FFmpeg's.
 *
 * An AvVideo starts with a magic word, and so does FFmpeg's VideoFile (zero
 * there), so a VideoFile pointer can be told apart without a second type. */
#ifndef LEGORRR_LIBRARY_VIDEO_AVFOUNDATION_H
#define LEGORRR_LIBRARY_VIDEO_AVFOUNDATION_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct AvVideo AvVideo;

#define AVVIDEO_MAGIC 0x41564656u

/* 1 when `video` points at an AvVideo. */
static inline int avvideo_is(const void* video)
{
    return video && *(const uint32_t*)video == AVVIDEO_MAGIC;
}

/* 1 when the file name is one AVFoundation plays here. */
int avvideo_handles(const char* path);

AvVideo* avvideo_open(const char* path, int withAudio);
void avvideo_close(AvVideo* video);
void avvideo_get_size(AvVideo* video, unsigned int* width, unsigned int* height);
void avvideo_get_rate(AvVideo* video, unsigned int* rate, unsigned int* scale);
unsigned int avvideo_get_frame_count(AvVideo* video);
unsigned int avvideo_get_duration(AvVideo* video);
void avvideo_start(AvVideo* video);
int avvideo_update(AvVideo* video, void* pixels, long pitch,
                   unsigned int bitCount, uint32_t redMask,
                   uint32_t greenMask, uint32_t blueMask);

#ifdef __cplusplus
}
#endif

#endif /* LEGORRR_LIBRARY_VIDEO_AVFOUNDATION_H */

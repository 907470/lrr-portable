// SPDX-License-Identifier: LGPL-3.0-or-later
/* The iOS video backend (video_avfoundation.h): AVAssetReader decodes the
 * file, one BGRA frame at a time, and its audio track as 16-bit PCM for an
 * SDL3 audio stream. Playback is paced as video_ffmpeg.cpp paces it: the
 * clock starts at video_start, a frame waits until its time, and frames
 * that are already late are dropped. It holds no game logic. */
#include "video_avfoundation.h"

#import <AVFoundation/AVFoundation.h>
#import <CoreMedia/CoreMedia.h>
#import <CoreVideo/CoreVideo.h>

#include <SDL3/SDL.h>

#include <math.h>
#include <string.h>
#include <strings.h>
#include <vector>

#pragma clang diagnostic ignored "-Wdeprecated-declarations"

struct AvVideo {
    uint32_t magic;
    AVAssetReader* reader;
    AVAssetReaderTrackOutput* videoOut;
    AVAssetReaderTrackOutput* audioOut;

    unsigned int width, height;
    unsigned int rate, scale;       /* frames per second: rate / scale */
    unsigned int frameCount, durationMs;

    bool started;
    Uint64 startTicks;
    bool havePts;
    double firstPts;

    int audioRate, audioChannels;
    bool audioInit;
    bool audioDone;
    SDL_AudioStream* audio;
};

namespace {

/* Reads audio ahead of the picture until about half a second is queued. */
void FeedAudio(AvVideo* v)
{
    if (!v->audioOut || !v->audio || v->audioDone) return;
    const int wanted = v->audioRate * v->audioChannels * 2 / 2;
    for (int guard = 0; guard < 64 && SDL_GetAudioStreamQueued(v->audio) < wanted; guard++) {
        CMSampleBufferRef sb = [v->audioOut copyNextSampleBuffer];
        if (!sb) {
            v->audioDone = true;
            return;
        }
        CMBlockBufferRef block = CMSampleBufferGetDataBuffer(sb);
        if (block) {
            size_t length = CMBlockBufferGetDataLength(block);
            std::vector<uint8_t> bytes(length);
            if (length && CMBlockBufferCopyDataBytes(block, 0, length, bytes.data()) == kCMBlockBufferNoErr) {
                SDL_PutAudioStreamData(v->audio, bytes.data(), (int)length);
            }
        }
        CFRelease(sb);
    }
}

/* One colour channel of 8 bits into the bits a mask names. */
inline uint32_t Pack(uint32_t value, uint32_t mask)
{
    if (!mask) return 0;
    int shift = __builtin_ctz(mask);
    int bits = __builtin_popcount(mask >> shift);
    return (value >> (8 - bits)) << shift;
}

void CopyFrame(const AvVideo* v, CVPixelBufferRef image, void* pixels, long pitch,
               unsigned int bitCount, uint32_t red, uint32_t green, uint32_t blue)
{
    CVPixelBufferLockBaseAddress(image, kCVPixelBufferLock_ReadOnly);
    const uint8_t* src = (const uint8_t*)CVPixelBufferGetBaseAddress(image);
    size_t srcPitch = CVPixelBufferGetBytesPerRow(image);
    size_t width = CVPixelBufferGetWidth(image);
    size_t height = CVPixelBufferGetHeight(image);
    if (width > v->width) width = v->width;
    if (height > v->height) height = v->height;
    uint8_t* dst = (uint8_t*)pixels;
    for (size_t y = 0; y < height; y++) {
        const uint8_t* s = src + y * srcPitch;
        uint8_t* d = dst + (size_t)y * (size_t)pitch;
        if (bitCount == 32 && red == 0xff0000 && green == 0xff00 && blue == 0xff) {
            memcpy(d, s, width * 4);
            continue;
        }
        for (size_t x = 0; x < width; x++) {
            uint32_t b8 = s[x * 4], g8 = s[x * 4 + 1], r8 = s[x * 4 + 2];
            uint32_t p = Pack(r8, red) | Pack(g8, green) | Pack(b8, blue);
            if (bitCount == 16) {
                d[x * 2] = (uint8_t)p;
                d[x * 2 + 1] = (uint8_t)(p >> 8);
            } else if (bitCount == 24) {
                d[x * 3] = (uint8_t)p;
                d[x * 3 + 1] = (uint8_t)(p >> 8);
                d[x * 3 + 2] = (uint8_t)(p >> 16);
            } else if (bitCount == 32) {
                memcpy(d + x * 4, &p, 4);
            }
        }
    }
    CVPixelBufferUnlockBaseAddress(image, kCVPixelBufferLock_ReadOnly);
}

} /* namespace */

extern "C" {

int avvideo_handles(const char* path)
{
    if (!path) return 0;
    const char* dot = strrchr(path, '.');
    if (!dot) return 0;
    return strcasecmp(dot, ".mp4") == 0 || strcasecmp(dot, ".m4v") == 0 ||
           strcasecmp(dot, ".mov") == 0;
}

AvVideo* avvideo_open(const char* path, int withAudio)
{
    if (!path || !*path) return NULL;
    @autoreleasepool {
        NSURL* url = [NSURL fileURLWithPath:[NSString stringWithUTF8String:path]];
        AVURLAsset* asset = [AVURLAsset URLAssetWithURL:url options:nil];
        NSArray<AVAssetTrack*>* videoTracks = [asset tracksWithMediaType:AVMediaTypeVideo];
        if (videoTracks.count == 0) {
            SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION, "video: no video track in %s", path);
            return NULL;
        }
        AVAssetTrack* videoTrack = videoTracks[0];

        NSError* error = nil;
        AVAssetReader* reader = [AVAssetReader assetReaderWithAsset:asset error:&error];
        if (!reader) {
            SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION, "video: cannot read %s: %s", path,
                        error.localizedDescription.UTF8String);
            return NULL;
        }
        NSDictionary* videoSettings = @{
            (id)kCVPixelBufferPixelFormatTypeKey : @(kCVPixelFormatType_32BGRA),
        };
        AVAssetReaderTrackOutput* videoOut =
            [AVAssetReaderTrackOutput assetReaderTrackOutputWithTrack:videoTrack
                                                       outputSettings:videoSettings];
        videoOut.alwaysCopiesSampleData = NO;
        if (![reader canAddOutput:videoOut]) return NULL;
        [reader addOutput:videoOut];

        int audioRate = 0, audioChannels = 0;
        AVAssetReaderTrackOutput* audioOut = nil;
        NSArray<AVAssetTrack*>* audioTracks = [asset tracksWithMediaType:AVMediaTypeAudio];
        if (withAudio && audioTracks.count > 0) {
            AVAssetTrack* audioTrack = audioTracks[0];
            id formatDescription = audioTrack.formatDescriptions.firstObject;
            const AudioStreamBasicDescription* asbd = formatDescription
                ? CMAudioFormatDescriptionGetStreamBasicDescription((__bridge CMAudioFormatDescriptionRef)formatDescription)
                : NULL;
            if (asbd && asbd->mSampleRate > 0 && asbd->mChannelsPerFrame > 0) {
                audioRate = (int)asbd->mSampleRate;
                audioChannels = (int)asbd->mChannelsPerFrame;
                NSDictionary* audioSettings = @{
                    AVFormatIDKey : @(kAudioFormatLinearPCM),
                    AVSampleRateKey : @(audioRate),
                    AVNumberOfChannelsKey : @(audioChannels),
                    AVLinearPCMBitDepthKey : @16,
                    AVLinearPCMIsFloatKey : @NO,
                    AVLinearPCMIsBigEndianKey : @NO,
                    AVLinearPCMIsNonInterleaved : @NO,
                };
                AVAssetReaderTrackOutput* out =
                    [AVAssetReaderTrackOutput assetReaderTrackOutputWithTrack:audioTrack
                                                               outputSettings:audioSettings];
                if ([reader canAddOutput:out]) {
                    [reader addOutput:out];
                    audioOut = out;
                }
            }
        }
        if (![reader startReading]) {
            SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION, "video: cannot start reading %s: %s", path,
                        reader.error.localizedDescription.UTF8String);
            return NULL;
        }

        AvVideo* v = new AvVideo();
        memset((void*)v, 0, sizeof(*v));
        v->magic = AVVIDEO_MAGIC;
        v->reader = reader;
        v->videoOut = videoOut;
        v->audioOut = audioOut;
        v->audioRate = audioRate;
        v->audioChannels = audioChannels;
        CGSize size = videoTrack.naturalSize;
        v->width = (unsigned int)lround(size.width);
        v->height = (unsigned int)lround(size.height);
        float fps = videoTrack.nominalFrameRate;
        if (!(fps > 0.5f)) fps = 15.0f;
        v->scale = 1000;
        v->rate = (unsigned int)lround(fps * 1000.0);
        double seconds = CMTimeGetSeconds(asset.duration);
        if (seconds > 0 && isfinite(seconds)) {
            v->durationMs = (unsigned int)lround(seconds * 1000.0);
            v->frameCount = (unsigned int)lround(seconds * fps);
        } else {
            v->durationMs = 0xffffffffu;
        }
        if (v->width == 0 || v->height == 0) {
            avvideo_close(v);
            return NULL;
        }
        return v;
    }
}

void avvideo_close(AvVideo* v)
{
    if (!v) return;
    if (v->reader) [v->reader cancelReading];
    if (v->audio) SDL_DestroyAudioStream(v->audio);
    if (v->audioInit) SDL_QuitSubSystem(SDL_INIT_AUDIO);
    v->reader = nil;
    v->videoOut = nil;
    v->audioOut = nil;
    delete v;
}

void avvideo_get_size(AvVideo* v, unsigned int* width, unsigned int* height)
{
    *width = v->width;
    *height = v->height;
}

void avvideo_get_rate(AvVideo* v, unsigned int* rate, unsigned int* scale)
{
    *rate = v->rate;
    *scale = v->scale;
}

unsigned int avvideo_get_frame_count(AvVideo* v)
{
    return v->frameCount;
}

unsigned int avvideo_get_duration(AvVideo* v)
{
    return v->durationMs;
}

void avvideo_start(AvVideo* v)
{
    if (v->started) return;
    v->started = true;
    if (v->audioOut && v->audioRate > 0 && SDL_InitSubSystem(SDL_INIT_AUDIO)) {
        v->audioInit = true;
        SDL_AudioSpec spec;
        SDL_zero(spec);
        spec.format = SDL_AUDIO_S16;
        spec.channels = v->audioChannels;
        spec.freq = v->audioRate;
        v->audio = SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &spec, NULL, NULL);
        if (v->audio) {
            FeedAudio(v);
            SDL_ResumeAudioStreamDevice(v->audio);
        } else {
            SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION, "video: no audio: %s", SDL_GetError());
        }
    }
    v->startTicks = SDL_GetTicksNS();
}

int avvideo_update(AvVideo* v, void* pixels, long pitch, unsigned int bitCount,
                   uint32_t redMask, uint32_t greenMask, uint32_t blueMask)
{
    if (bitCount != 16 && bitCount != 24 && bitCount != 32) return 0;
    if (!v->started) avvideo_start(v);

    const double frameSeconds = (double)v->scale / (double)v->rate;
    CMSampleBufferRef current = NULL;
    double due = 0;
    for (;;) {
        CMSampleBufferRef next = [v->videoOut copyNextSampleBuffer];
        if (!next) {
            if (!current) return 0;   /* the end of the movie */
            break;                    /* show the last frame, late or not */
        }
        if (current) CFRelease(current);
        current = next;
        double pts = CMTimeGetSeconds(CMSampleBufferGetPresentationTimeStamp(current));
        if (!v->havePts) {
            v->havePts = true;
            v->firstPts = pts;
        }
        due = pts - v->firstPts;
        double now = (double)(SDL_GetTicksNS() - v->startTicks) / (double)SDL_NS_PER_SECOND;
        if (now - due > 2 * frameSeconds) continue;   /* far too late: drop it */
        break;
    }

    double now = (double)(SDL_GetTicksNS() - v->startTicks) / (double)SDL_NS_PER_SECOND;
    if (due > now) SDL_DelayNS((Uint64)((due - now) * (double)SDL_NS_PER_SECOND));
    FeedAudio(v);

    CVImageBufferRef image = CMSampleBufferGetImageBuffer(current);
    if (image) CopyFrame(v, image, pixels, pitch, bitCount, redMask, greenMask, blueMask);
    CFRelease(current);
    return image ? 1 : 0;
}

} /* extern "C" */

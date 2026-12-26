// SPDX-License-Identifier: LGPL-3.0-or-later
/* The audio library (ADR 0007, [library:audio]): SDL3 audio, and miniaudio
 * for the CD tracks' files. See audio_sdl.h for the interface. */
#include "audio_sdl.h"
#include "library/game_folder.h"

#include <SDL3/SDL.h>

#include "miniaudio.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <random>
#include <set>
#include <string>
#include <vector>

/* --- DirectSound ---------------------------------------------------------- */

struct AudioListener {
    AudioDevice* device;
    float pos[3];
    float front[3];
    float top[3];
    float rolloff;
};

struct AudioDevice {
    SDL_AudioDeviceID id;
    LONG volume;                 /* the primary buffer's */
    AudioListener listener;
    std::set<AudioBuffer*> buffers3D;
};

struct AudioBuffer {
    AudioDevice* device;
    int refs;
    bool primary;
    std::shared_ptr<std::vector<Uint8>> data;
    DWORD size;
    DWORD blockAlign;
    SDL_AudioSpec spec;     /* the buffer's own format */
    SDL_AudioStream* stream; /* fed float stereo at the buffer's rate */
    bool bound;
    /* Under the stream's lock: the mix reads them. */
    DWORD cursor;   /* the next byte the stream is fed */
    bool playing;
    bool looping;
    float pan[2];   /* the channels' gains, which the feed ramps to */
    float fed[2];   /* the channels' gains at the end of the last feed */
    LONG volume;
    /* IDirectSound3DBuffer. */
    bool is3D;
    DWORD mode3D;
    float pos[3];
    float minDistance;
    float maxDistance;
};

namespace audio_sdl_detail {

float GainOfVolume(LONG volume)
{
    if (volume <= -10000) return 0.0f;
    if (volume >= 0) return 1.0f;
    return powf(10.0f, (float)volume / 2000.0f);
}

/* DirectSound's default rolloff: full gain inside the minimum distance,
 * minimum / distance (to the rolloff factor's power) beyond it, and silence
 * at the maximum distance (DSBCAPS_MUTE3DATMAXDISTANCE). The pan: the far
 * channel's gain is 1 - |sin azimuth|, where sin azimuth is the offset's
 * component along the listener's right (top x front, DirectSound's
 * coordinates being left-handed) over its length. */
void GainsOf3D(const float offset[3], const float front[3], const float top[3],
               float minDistance, float maxDistance, float rolloff,
               float* left, float* right)
{
    *left = *right = 1.0f;
    float distance = sqrtf(offset[0] * offset[0] + offset[1] * offset[1] +
                           offset[2] * offset[2]);
    float gain = 1.0f;
    if (distance >= maxDistance) gain = 0.0f;
    else if (distance > minDistance && minDistance > 0.0f) {
        gain = powf(minDistance / distance, rolloff);
    }
    float side[3] = {
        top[1] * front[2] - top[2] * front[1],
        top[2] * front[0] - top[0] * front[2],
        top[0] * front[1] - top[1] * front[0],
    };
    float sideLength = sqrtf(side[0] * side[0] + side[1] * side[1] + side[2] * side[2]);
    float pan = 0.0f;
    if (distance > 1.0e-6f && sideLength > 1.0e-6f) {
        pan = (offset[0] * side[0] + offset[1] * side[1] + offset[2] * side[2]) /
              (distance * sideLength);
        pan = std::max(-1.0f, std::min(1.0f, pan));
    }
    *left = gain * (pan > 0.0f ? 1.0f - pan : 1.0f);
    *right = gain * (pan < 0.0f ? 1.0f + pan : 1.0f);
}

float GainOfFader(DWORD value)
{
    return (float)std::min<DWORD>(value, 0xffff) / 65535.0f;
}

} // namespace audio_sdl_detail

namespace {

using audio_sdl_detail::GainOfVolume;

/* The 3D gains of a buffer, per channel; 1 for a 2D buffer. */
void GainsOf3D(const AudioBuffer* buffer, float* left, float* right)
{
    *left = *right = 1.0f;
    if (!buffer->is3D || buffer->mode3D == AUDIO_3D_MODE_DISABLE) return;
    const AudioListener& listener = buffer->device->listener;
    if (buffer->mode3D == AUDIO_3D_MODE_HEADRELATIVE) {
        static const float kFront[3] = { 0.0f, 0.0f, 1.0f };
        static const float kTop[3] = { 0.0f, 1.0f, 0.0f };
        audio_sdl_detail::GainsOf3D(buffer->pos, kFront, kTop, buffer->minDistance,
                                    buffer->maxDistance, listener.rolloff, left, right);
        return;
    }
    float offset[3] = {
        buffer->pos[0] - listener.pos[0],
        buffer->pos[1] - listener.pos[1],
        buffer->pos[2] - listener.pos[2],
    };
    audio_sdl_detail::GainsOf3D(offset, listener.front, listener.top, buffer->minDistance,
                                buffer->maxDistance, listener.rolloff, left, right);
}

/* The buffer's volume is the stream's gain; the 3D gains are the feed's. */
void ApplyGain(AudioBuffer* buffer)
{
    if (!buffer->stream) return;
    float left, right;
    GainsOf3D(buffer, &left, &right);
    SDL_SetAudioStreamGain(buffer->stream, GainOfVolume(buffer->volume));
    SDL_LockAudioStream(buffer->stream);
    buffer->pan[0] = left;
    buffer->pan[1] = right;
    if (!buffer->playing) {
        /* Nothing is playing to ramp from. */
        buffer->fed[0] = left;
        buffer->fed[1] = right;
    }
    SDL_UnlockAudioStream(buffer->stream);
}

/* The stream's input: float stereo at the buffer's rate. */
const int kFedFrameBytes = (int)sizeof(float) * 2;

/* One of the buffer's samples at frame, channel, as a float. */
float SampleAt(const AudioBuffer* buffer, const Uint8* frame, int channel)
{
    if (buffer->spec.format == SDL_AUDIO_U8) {
        return ((float)frame[channel] - 128.0f) / 128.0f;
    }
    const Uint8* bytes = frame + 2 * channel;
    return (float)(Sint16)(bytes[0] | (bytes[1] << 8)) / 32768.0f;
}

/* The stream's get callback, on the audio thread with the stream locked:
 * feed it from the cursor, wrapping a looping buffer and stopping at the
 * end of a one-shot, as float stereo with the channels' gains ramped from
 * the last feed's to the current ones. */
void SDLCALL FeedBuffer(void* userdata, SDL_AudioStream* stream,
                        int additional, int total)
{
    (void)total;
    AudioBuffer* buffer = static_cast<AudioBuffer*>(userdata);
    if (buffer->size == 0) {
        buffer->playing = false;
        return;
    }
    const int channels = buffer->spec.channels;
    const DWORD blockAlign = buffer->blockAlign;
    int frames = (additional + kFedFrameBytes - 1) / kFedFrameBytes;
    const float step[2] = {
        frames > 0 ? (buffer->pan[0] - buffer->fed[0]) / (float)frames : 0.0f,
        frames > 0 ? (buffer->pan[1] - buffer->fed[1]) / (float)frames : 0.0f,
    };
    float out[512 * 2];
    while (frames > 0 && buffer->playing) {
        DWORD left = (buffer->size - buffer->cursor) / blockAlign;
        if (left == 0) {
            if (buffer->looping) {
                buffer->cursor = 0;
                continue;
            }
            buffer->playing = false;
            /* Let the resampler's held-back tail out, so the queue drains
             * and GetStatus sees the end. */
            SDL_FlushAudioStream(stream);
            break;
        }
        int count = (int)std::min<DWORD>(left, (DWORD)std::min(frames, 512));
        const Uint8* in = buffer->data->data() + buffer->cursor;
        for (int i = 0; i < count; i++, in += blockAlign) {
            buffer->fed[0] += step[0];
            buffer->fed[1] += step[1];
            float l = SampleAt(buffer, in, 0);
            float r = channels > 1 ? SampleAt(buffer, in, 1) : l;
            out[2 * i] = l * buffer->fed[0];
            out[2 * i + 1] = r * buffer->fed[1];
        }
        SDL_PutAudioStreamData(stream, out, count * kFedFrameBytes);
        buffer->cursor += (DWORD)count * blockAlign;
        frames -= count;
    }
    buffer->fed[0] = buffer->pan[0];
    buffer->fed[1] = buffer->pan[1];
}

bool SpecOfFormat(const WAVEFORMATEX* format, SDL_AudioSpec* spec)
{
    if (!format || format->wFormatTag != WAVE_FORMAT_PCM) return false;
    /* DirectSound 6's PCM: mono or stereo, 8 or 16 bits. */
    if (format->nChannels < 1 || format->nChannels > 2) return false;
    if (format->nSamplesPerSec == 0) return false;
    if (format->wBitsPerSample == 8) spec->format = SDL_AUDIO_U8;
    else if (format->wBitsPerSample == 16) spec->format = SDL_AUDIO_S16LE;
    else return false;
    spec->channels = format->nChannels;
    spec->freq = (int)format->nSamplesPerSec;
    return true;
}

AudioBuffer* NewBuffer(AudioDevice* device)
{
    AudioBuffer* buffer = new AudioBuffer();
    buffer->device = device;
    buffer->refs = 1;
    buffer->blockAlign = 1;
    buffer->minDistance = 1.0f;     /* DS3D_DEFAULTMINDISTANCE */
    buffer->maxDistance = 1.0e9f;   /* DS3D_DEFAULTMAXDISTANCE */
    buffer->pan[0] = buffer->pan[1] = 1.0f;
    buffer->fed[0] = buffer->fed[1] = 1.0f;
    return buffer;
}

bool OpenStream(AudioBuffer* buffer)
{
    SDL_AudioSpec fed = { SDL_AUDIO_F32, 2, buffer->spec.freq };
    buffer->stream = SDL_CreateAudioStream(&fed, &fed);
    if (!buffer->stream) return false;
    SDL_SetAudioStreamGetCallback(buffer->stream, FeedBuffer, buffer);
    ApplyGain(buffer);
    return true;
}

} // namespace

extern "C" {

long audio_create(AudioDevice** device)
{
    *device = NULL;
    if (!SDL_WasInit(SDL_INIT_AUDIO) && !SDL_InitSubSystem(SDL_INIT_AUDIO)) {
        SDL_LogWarn(SDL_LOG_CATEGORY_AUDIO, "audio: %s", SDL_GetError());
        return AUDIO_ERR_NODRIVER;
    }
    SDL_AudioDeviceID id = SDL_OpenAudioDevice(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, NULL);
    if (id == 0) {
        SDL_LogWarn(SDL_LOG_CATEGORY_AUDIO, "audio: %s", SDL_GetError());
        return AUDIO_ERR_NODRIVER;
    }
    AudioDevice* created = new AudioDevice();
    created->id = id;
    created->volume = 0;
    created->listener.device = created;
    created->listener.front[2] = 1.0f;  /* DS3D's default orientation */
    created->listener.top[1] = 1.0f;
    created->listener.rolloff = 1.0f;
    *device = created;
    return AUDIO_OK;
}

unsigned long audio_release(AudioDevice* device)
{
    if (device) {
        /* Closing the device unbinds every stream; buffers the unit still
         * holds stay valid and silent. */
        SDL_CloseAudioDevice(device->id);
        device->id = 0;
    }
    return 0;
}

long audio_set_cooperative_level(AudioDevice* device, void* window, DWORD level)
{
    (void)device;
    (void)window;
    (void)level;
    return AUDIO_OK;
}

long audio_create_buffer(AudioDevice* device, DWORD flags, DWORD bytes,
                         const WAVEFORMATEX* format, AudioBuffer** buffer)
{
    *buffer = NULL;
    if (!device) return AUDIO_ERR_INVALIDPARAM;
    if (flags & AUDIO_BUFFER_PRIMARY) {
        AudioBuffer* primary = NewBuffer(device);
        primary->primary = true;
        *buffer = primary;
        return AUDIO_OK;
    }
    SDL_AudioSpec spec;
    if (!SpecOfFormat(format, &spec)) return AUDIO_ERR_BADFORMAT;
    if (bytes == 0) return AUDIO_ERR_INVALIDPARAM;

    AudioBuffer* created = NewBuffer(device);
    created->spec = spec;
    created->blockAlign = (DWORD)SDL_AUDIO_FRAMESIZE(spec);
    created->size = bytes - bytes % created->blockAlign;
    created->data = std::make_shared<std::vector<Uint8>>(bytes, Uint8(spec.format == SDL_AUDIO_U8 ? 0x80 : 0));
    if (!OpenStream(created)) {
        delete created;
        return AUDIO_ERR_OUTOFMEMORY;
    }
    *buffer = created;
    return AUDIO_OK;
}

long audio_duplicate_buffer(AudioDevice* device, AudioBuffer* original,
                            AudioBuffer** duplicate)
{
    *duplicate = NULL;
    if (!device || !original || original->primary) return AUDIO_ERR_INVALIDPARAM;
    AudioBuffer* created = NewBuffer(device);
    created->spec = original->spec;
    created->blockAlign = original->blockAlign;
    created->size = original->size;
    created->data = original->data;
    created->volume = original->volume;
    if (!OpenStream(created)) {
        delete created;
        return AUDIO_ERR_OUTOFMEMORY;
    }
    *duplicate = created;
    return AUDIO_OK;
}

long audio_buffer_query_listener(AudioBuffer* buffer, AudioListener** listener)
{
    *listener = NULL;
    if (!buffer || !buffer->primary) return AUDIO_ERR_INVALIDPARAM;
    *listener = &buffer->device->listener;
    return AUDIO_OK;
}

long audio_buffer_query_3d(AudioBuffer* buffer, AudioBuffer** buffer3D)
{
    *buffer3D = NULL;
    if (!buffer || buffer->primary) return AUDIO_ERR_INVALIDPARAM;
    if (!buffer->is3D) {
        buffer->is3D = true;
        buffer->device->buffers3D.insert(buffer);
    }
    buffer->refs++;
    *buffer3D = buffer;
    return AUDIO_OK;
}

unsigned long audio_buffer_release(AudioBuffer* buffer)
{
    if (!buffer) return 0;
    if (--buffer->refs > 0) return (unsigned long)buffer->refs;
    if (buffer->is3D) buffer->device->buffers3D.erase(buffer);
    if (buffer->stream) SDL_DestroyAudioStream(buffer->stream);
    delete buffer;
    return 0;
}

long audio_buffer_set_format(AudioBuffer* buffer, const WAVEFORMATEX* format)
{
    /* Only the primary buffer's format is set: SDL mixes in the device's
     * own format. */
    (void)format;
    return buffer && buffer->primary ? AUDIO_OK : AUDIO_ERR_INVALIDPARAM;
}

long audio_buffer_play(AudioBuffer* buffer, DWORD reserved1, DWORD priority,
                       DWORD flags)
{
    (void)reserved1;
    (void)priority;
    if (!buffer) return AUDIO_ERR_INVALIDPARAM;
    if (buffer->primary) return AUDIO_OK;
    SDL_LockAudioStream(buffer->stream);
    if (!buffer->playing) {
        buffer->fed[0] = buffer->pan[0];
        buffer->fed[1] = buffer->pan[1];
    }
    buffer->playing = true;
    buffer->looping = (flags & AUDIO_PLAY_LOOPING) != 0;
    SDL_UnlockAudioStream(buffer->stream);
    if (!buffer->bound && buffer->device->id != 0) {
        buffer->bound = SDL_BindAudioStream(buffer->device->id, buffer->stream);
    }
    return AUDIO_OK;
}

long audio_buffer_stop(AudioBuffer* buffer)
{
    if (!buffer) return AUDIO_ERR_INVALIDPARAM;
    if (buffer->primary) return AUDIO_OK;
    SDL_LockAudioStream(buffer->stream);
    buffer->playing = false;
    SDL_ClearAudioStream(buffer->stream);
    SDL_UnlockAudioStream(buffer->stream);
    if (buffer->bound) {
        SDL_UnbindAudioStream(buffer->stream);
        buffer->bound = false;
    }
    return AUDIO_OK;
}

long audio_buffer_set_current_position(AudioBuffer* buffer, DWORD position)
{
    if (!buffer || buffer->primary) return AUDIO_ERR_INVALIDPARAM;
    SDL_LockAudioStream(buffer->stream);
    buffer->cursor = std::min(position - position % buffer->blockAlign, buffer->size);
    SDL_ClearAudioStream(buffer->stream);
    SDL_UnlockAudioStream(buffer->stream);
    return AUDIO_OK;
}

long audio_buffer_get_current_position(AudioBuffer* buffer, DWORD* play,
                                       DWORD* write)
{
    if (!buffer || buffer->primary || buffer->size == 0) return AUDIO_ERR_INVALIDPARAM;
    SDL_LockAudioStream(buffer->stream);
    /* The play cursor trails the fed cursor by what the stream still
     * holds, which it holds as float stereo frames. */
    int queued = SDL_GetAudioStreamQueued(buffer->stream);
    DWORD cursor = buffer->cursor;
    SDL_UnlockAudioStream(buffer->stream);
    DWORD behind = queued > 0
        ? (DWORD)(((unsigned long long)queued / kFedFrameBytes * buffer->blockAlign) % buffer->size)
        : 0;
    DWORD position = (cursor + buffer->size - behind) % buffer->size;
    if (play) *play = position;
    if (write) *write = cursor % buffer->size;
    return AUDIO_OK;
}

long audio_buffer_get_status(AudioBuffer* buffer, DWORD* status)
{
    if (!buffer) return AUDIO_ERR_INVALIDPARAM;
    *status = 0;
    if (buffer->primary) {
        *status = AUDIO_STATUS_PLAYING | AUDIO_STATUS_LOOPING;
        return AUDIO_OK;
    }
    SDL_LockAudioStream(buffer->stream);
    if (buffer->playing) {
        *status = AUDIO_STATUS_PLAYING | (buffer->looping ? AUDIO_STATUS_LOOPING : 0);
    } else if (buffer->bound && SDL_GetAudioStreamQueued(buffer->stream) > 0) {
        /* Fed to the end, but the end is still playing. */
        *status = AUDIO_STATUS_PLAYING;
    }
    SDL_UnlockAudioStream(buffer->stream);
    return AUDIO_OK;
}

long audio_buffer_set_volume(AudioBuffer* buffer, LONG volume)
{
    if (!buffer) return AUDIO_ERR_INVALIDPARAM;
    if (volume > 0 || volume < -10000) return AUDIO_ERR_INVALIDPARAM;
    if (buffer->primary) {
        buffer->device->volume = volume;
        if (buffer->device->id != 0) {
            SDL_SetAudioDeviceGain(buffer->device->id, GainOfVolume(volume));
        }
        return AUDIO_OK;
    }
    buffer->volume = volume;
    ApplyGain(buffer);
    return AUDIO_OK;
}

long audio_buffer_get_volume(AudioBuffer* buffer, LONG* volume)
{
    if (!buffer) return AUDIO_ERR_INVALIDPARAM;
    *volume = buffer->primary ? buffer->device->volume : buffer->volume;
    return AUDIO_OK;
}

long audio_buffer_get_frequency(AudioBuffer* buffer, DWORD* frequency)
{
    if (!buffer || buffer->primary) return AUDIO_ERR_INVALIDPARAM;
    *frequency = (DWORD)buffer->spec.freq;
    return AUDIO_OK;
}

long audio_buffer_lock(AudioBuffer* buffer, DWORD offset, DWORD bytes,
                       void** audio1, DWORD* bytes1, void** audio2,
                       DWORD* bytes2, DWORD flags)
{
    (void)flags;
    if (!buffer || buffer->primary || offset >= buffer->size || bytes > buffer->size) {
        return AUDIO_ERR_INVALIDPARAM;
    }
    SDL_LockAudioStream(buffer->stream);
    Uint8* data = buffer->data->data();
    DWORD first = std::min(bytes, buffer->size - offset);
    *audio1 = data + offset;
    *bytes1 = first;
    if (audio2) *audio2 = first < bytes ? data : NULL;
    if (bytes2) *bytes2 = bytes - first;
    return AUDIO_OK;
}

long audio_buffer_unlock(AudioBuffer* buffer, void* audio1, DWORD bytes1,
                         void* audio2, DWORD bytes2)
{
    (void)audio1;
    (void)bytes1;
    (void)audio2;
    (void)bytes2;
    if (!buffer || buffer->primary) return AUDIO_ERR_INVALIDPARAM;
    SDL_UnlockAudioStream(buffer->stream);
    return AUDIO_OK;
}

long audio_buffer_restore(AudioBuffer* buffer)
{
    (void)buffer;
    return AUDIO_OK;
}

long audio_buffer_set_3d_mode(AudioBuffer* buffer, DWORD mode, DWORD apply)
{
    (void)apply;
    if (!buffer || !buffer->is3D) return AUDIO_ERR_INVALIDPARAM;
    buffer->mode3D = mode;
    ApplyGain(buffer);
    return AUDIO_OK;
}

long audio_buffer_set_3d_position(AudioBuffer* buffer, float x, float y,
                                  float z, DWORD apply)
{
    (void)apply;
    if (!buffer || !buffer->is3D) return AUDIO_ERR_INVALIDPARAM;
    buffer->pos[0] = x;
    buffer->pos[1] = y;
    buffer->pos[2] = z;
    ApplyGain(buffer);
    return AUDIO_OK;
}

long audio_buffer_set_min_distance(AudioBuffer* buffer, float distance,
                                   DWORD apply)
{
    (void)apply;
    if (!buffer || !buffer->is3D) return AUDIO_ERR_INVALIDPARAM;
    buffer->minDistance = distance;
    ApplyGain(buffer);
    return AUDIO_OK;
}

long audio_buffer_set_max_distance(AudioBuffer* buffer, float distance,
                                   DWORD apply)
{
    (void)apply;
    if (!buffer || !buffer->is3D) return AUDIO_ERR_INVALIDPARAM;
    buffer->maxDistance = distance;
    ApplyGain(buffer);
    return AUDIO_OK;
}

long audio_listener_set_position(AudioListener* listener, float x, float y,
                                 float z, DWORD apply)
{
    (void)apply;
    if (!listener) return AUDIO_ERR_INVALIDPARAM;
    listener->pos[0] = x;
    listener->pos[1] = y;
    listener->pos[2] = z;
    return AUDIO_OK;
}

long audio_listener_set_orientation(AudioListener* listener, float frontX,
                                    float frontY, float frontZ, float topX,
                                    float topY, float topZ, DWORD apply)
{
    (void)apply;
    if (!listener) return AUDIO_ERR_INVALIDPARAM;
    listener->front[0] = frontX;
    listener->front[1] = frontY;
    listener->front[2] = frontZ;
    listener->top[0] = topX;
    listener->top[1] = topY;
    listener->top[2] = topZ;
    return AUDIO_OK;
}

long audio_listener_set_doppler_factor(AudioListener* listener, float factor,
                                       DWORD apply)
{
    /* Doppler follows velocities, which the units never set: no shift. */
    (void)factor;
    (void)apply;
    return listener ? AUDIO_OK : AUDIO_ERR_INVALIDPARAM;
}

long audio_listener_set_rolloff_factor(AudioListener* listener, float factor,
                                       DWORD apply)
{
    (void)apply;
    if (!listener) return AUDIO_ERR_INVALIDPARAM;
    listener->rolloff = factor;
    return AUDIO_OK;
}

long audio_listener_commit_deferred_settings(AudioListener* listener)
{
    if (!listener) return AUDIO_ERR_INVALIDPARAM;
    /* The listener moved: re-attenuate every 3D buffer. */
    for (AudioBuffer* buffer : listener->device->buffers3D) ApplyGain(buffer);
    return AUDIO_OK;
}

} /* extern "C" */

/* --- mmio ----------------------------------------------------------------- */

/* An mmio handle reads a file through a window of kMmioWindow bytes, not
 * whole: a streamed sound's file runs to megabytes, and a 3DS has no memory
 * to hold them. A memory handle (FOURCC_MEM) has the caller's buffer as its
 * one window. size and pos are positions in the file; data holds the bytes
 * from windowStart for windowLen of them. */
struct HMMIO__ {
    SDL_IOStream* io;
    std::vector<char> window;
    char* data;
    LONG size;
    LONG pos;
    LONG windowStart;
    LONG windowLen;
};

namespace {

DWORD ReadLe32(const char* bytes)
{
    const unsigned char* b = reinterpret_cast<const unsigned char*>(bytes);
    return (DWORD)b[0] | ((DWORD)b[1] << 8) | ((DWORD)b[2] << 16) | ((DWORD)b[3] << 24);
}

const LONG kMmioWindow = 64 * 1024;

/* Make the window cover the position (a file handle reads the next
 * kMmioWindow bytes from it). At or past the end it is empty, so that
 * pchNext and pchEndRead meet. False when the file cannot be read. */
bool MmioFill(HMMIO hmmio, LONG pos)
{
    if (!hmmio->io) return true;
    if (pos >= hmmio->windowStart && pos < hmmio->windowStart + hmmio->windowLen) return true;
    hmmio->windowStart = pos;
    hmmio->windowLen = 0;
    if (pos < 0 || pos >= hmmio->size) return pos >= 0;
    if (hmmio->window.empty()) hmmio->window.resize((size_t)kMmioWindow);
    if (SDL_SeekIO(hmmio->io, pos, SDL_IO_SEEK_SET) < 0) return false;
    size_t want = (size_t)std::min<LONG>(kMmioWindow, hmmio->size - pos);
    size_t got = SDL_ReadIO(hmmio->io, hmmio->window.data(), want);
    hmmio->windowLen = (LONG)got;
    hmmio->data = hmmio->window.data();
    return got > 0;
}

/* Up to count bytes at a position, from the window or windows that hold
 * them: how many were read. */
LONG MmioPeek(HMMIO hmmio, LONG pos, char* out, LONG count)
{
    LONG done = 0;
    while (done < count && pos + done < hmmio->size) {
        if (!MmioFill(hmmio, pos + done)) break;
        LONG at = pos + done - hmmio->windowStart;
        LONG n = std::min(count - done, hmmio->windowLen - at);
        if (n <= 0) break;
        memcpy(out + done, hmmio->data + at, (size_t)n);
        done += n;
    }
    return done;
}

bool MmioPeekLe32(HMMIO hmmio, LONG pos, DWORD* value)
{
    char bytes[4];
    if (MmioPeek(hmmio, pos, bytes, 4) != 4) return false;
    *value = ReadLe32(bytes);
    return true;
}

/* The chunk header at the position, which moves past it (and past a RIFF
 * or LIST form type). */
bool ReadChunkHeader(HMMIO hmmio, LONG end, MMCKINFO* chunk)
{
    DWORD id, size;
    if (hmmio->pos < 0 || (long long)hmmio->pos + 8 > end) return false;
    if (!MmioPeekLe32(hmmio, hmmio->pos, &id) || !MmioPeekLe32(hmmio, hmmio->pos + 4, &size)) return false;
    chunk->ckid = id;
    chunk->cksize = size;
    chunk->dwDataOffset = (DWORD)hmmio->pos + 8;
    chunk->dwFlags = 0;
    chunk->fccType = 0;
    hmmio->pos += 8;
    if (chunk->ckid == FOURCC_RIFF || chunk->ckid == FOURCC_LIST) {
        DWORD type;
        if ((long long)hmmio->pos + 4 > end) return false;
        if (!MmioPeekLe32(hmmio, hmmio->pos, &type)) return false;
        chunk->fccType = type;
        hmmio->pos += 4;
    }
    return true;
}

} // namespace

extern "C" {

HMMIO audio_mmio_open(const char* path, LPMMIOINFO info, DWORD flags)
{
    (void)flags;
    HMMIO hmmio = new HMMIO__();
    hmmio->io = NULL;
    hmmio->data = NULL;
    hmmio->size = 0;
    hmmio->pos = 0;
    hmmio->windowStart = 0;
    hmmio->windowLen = 0;
    if (info && info->fccIOProc == FOURCC_MEM) {
        hmmio->data = info->pchBuffer;
        hmmio->size = info->cchBuffer;
        hmmio->windowLen = info->cchBuffer;
    } else {
        Sint64 length = -1;
        hmmio->io = path ? SDL_IOFromFile(path, "rb") : NULL;
        if (hmmio->io) length = SDL_GetIOSize(hmmio->io);
        if (!hmmio->io || length < 0 || length > 0x7fffffff) {
            if (hmmio->io) SDL_CloseIO(hmmio->io);
            delete hmmio;
            if (info) info->wErrorRet = MMIOERR_CANNOTOPEN;
            return NULL;
        }
        hmmio->size = (LONG)length;
        hmmio->windowStart = -1;
        MmioFill(hmmio, 0);
    }
    if ((!hmmio->data && hmmio->size > 0) || hmmio->size < 0) {
        if (hmmio->io) SDL_CloseIO(hmmio->io);
        delete hmmio;
        if (info) info->wErrorRet = MMIOERR_CANNOTOPEN;
        return NULL;
    }
    return hmmio;
}

MMRESULT audio_mmio_close(HMMIO hmmio, UINT flags)
{
    (void)flags;
    if (!hmmio) return MMSYSERR_INVALHANDLE;
    if (hmmio->io) SDL_CloseIO(hmmio->io);
    delete hmmio;
    return MMSYSERR_NOERROR;
}

LONG audio_mmio_read(HMMIO hmmio, HPSTR buffer, LONG bytes)
{
    if (!hmmio || bytes < 0) return -1;
    LONG left = hmmio->size - hmmio->pos;
    if (left < 0) left = 0;
    LONG count = MmioPeek(hmmio, hmmio->pos, buffer, std::min(bytes, left));
    hmmio->pos += count;
    return count;
}

LONG audio_mmio_seek(HMMIO hmmio, LONG offset, int origin)
{
    if (!hmmio) return -1;
    long long base = origin == SEEK_CUR ? hmmio->pos : origin == SEEK_END ? hmmio->size : 0;
    long long pos = base + offset;
    if (pos < 0 || pos > hmmio->size) return -1;
    hmmio->pos = (LONG)pos;
    return hmmio->pos;
}

/* The I/O buffer is the window over the position, so advancing past its
 * end moves the window on, and past the file's end finds nothing more. */
MMRESULT audio_mmio_get_info(HMMIO hmmio, LPMMIOINFO info, UINT flags)
{
    (void)flags;
    if (!hmmio || !info) return MMSYSERR_INVALHANDLE;
    if (!MmioFill(hmmio, hmmio->pos)) return MMIOERR_CANNOTREAD;
    memset(info, 0, sizeof(*info));
    info->cchBuffer = hmmio->windowLen;
    info->pchBuffer = hmmio->data;
    info->pchNext = hmmio->data + (hmmio->pos - hmmio->windowStart);
    info->pchEndRead = hmmio->data + hmmio->windowLen;
    info->pchEndWrite = hmmio->data + hmmio->windowLen;
    info->lDiskOffset = hmmio->windowStart + hmmio->windowLen;
    info->hmmio = hmmio;
    return MMSYSERR_NOERROR;
}

MMRESULT audio_mmio_set_info(HMMIO hmmio, const MMIOINFO* info, UINT flags)
{
    (void)flags;
    if (!hmmio || !info) return MMSYSERR_INVALHANDLE;
    hmmio->pos = hmmio->windowStart + (LONG)(info->pchNext - hmmio->data);
    return MMSYSERR_NOERROR;
}

MMRESULT audio_mmio_advance(HMMIO hmmio, LPMMIOINFO info, UINT flags)
{
    if (!hmmio || !info) return MMSYSERR_INVALHANDLE;
    audio_mmio_set_info(hmmio, info, flags);
    return audio_mmio_get_info(hmmio, info, flags);
}

MMRESULT audio_mmio_descend(HMMIO hmmio, LPMMCKINFO chunk,
                            const MMCKINFO* parent, UINT flags)
{
    if (!hmmio || !chunk) return MMSYSERR_INVALHANDLE;
    LONG end = hmmio->size;
    if (parent) {
        long long parentEnd = (long long)parent->dwDataOffset + parent->cksize;
        if (parentEnd < end) end = (LONG)parentEnd;
    }
    FOURCC wantId = chunk->ckid;
    FOURCC wantType = chunk->fccType;
    for (;;) {
        LONG start = hmmio->pos;
        MMCKINFO found;
        if (!ReadChunkHeader(hmmio, end, &found)) {
            hmmio->pos = start;
            return MMIOERR_CHUNKNOTFOUND;
        }
        bool match = true;
        if (flags & MMIO_FINDCHUNK) match = found.ckid == wantId;
        else if (flags & MMIO_FINDRIFF) match = found.ckid == FOURCC_RIFF && found.fccType == wantType;
        else if (flags & MMIO_FINDLIST) match = found.ckid == FOURCC_LIST && found.fccType == wantType;
        if (match) {
            *chunk = found;
            return MMSYSERR_NOERROR;
        }
        long long next = (long long)found.dwDataOffset + found.cksize + (found.cksize & 1);
        if (next > end) {
            hmmio->pos = start;
            return MMIOERR_CHUNKNOTFOUND;
        }
        hmmio->pos = (LONG)next;
    }
}

MMRESULT audio_mmio_ascend(HMMIO hmmio, LPMMCKINFO chunk, UINT flags)
{
    (void)flags;
    if (!hmmio || !chunk) return MMSYSERR_INVALHANDLE;
    long long next = (long long)chunk->dwDataOffset + chunk->cksize + (chunk->cksize & 1);
    if (next > hmmio->size) next = hmmio->size;
    hmmio->pos = (LONG)next;
    return MMSYSERR_NOERROR;
}

} /* extern "C" */

/* --- MCI cdaudio ------------------------------------------------------------ */

namespace {

/* MCI's error codes (mmsystem.h). */
const MCIERROR kMciErrUnrecognizedCommand = 261;  /* MCIERR_BASE + 5 */
const MCIERROR kMciErrInvalidDeviceName = MCIERR_INVALID_DEVICE_NAME;
const MCIERROR kMciErrDeviceNotReady = 276;       /* MCIERR_BASE + 20 */
const MCIERROR kMciErrOutOfRange = 282;           /* MCIERR_BASE + 26 */

const int kCdRate = 44100;
const int kCdChannels = 2;

struct CdAudio {
    bool open;
    bool playing;      /* under the stream's lock */
    int track;         /* 1-based, under the stream's lock */
    bool decoding;
    ma_uint64 frames;  /* decoded of the current file, under the stream's lock */
    ma_decoder decoder;
    SDL_AudioDeviceID device;
    SDL_AudioStream* stream;
};

CdAudio s_cd;

/* The mixer's CD-audio fader, per channel: 0 to 65535. */
std::atomic<DWORD> s_cdFader[kCdChannels] = { { 0xffff }, { 0xffff } };

struct FindEntry {
    const char* want;
    std::string found;
};

SDL_EnumerationResult SDLCALL FindEntryNoCase(void* userdata, const char* dirname,
                                              const char* fname)
{
    (void)dirname;
    FindEntry* find = static_cast<FindEntry*>(userdata);
    if (SDL_strcasecmp(fname, find->want) == 0) {
        find->found = fname;
        return SDL_ENUM_SUCCESS;
    }
    return SDL_ENUM_CONTINUE;
}

/* The name of an entry of dir that matches want without case, or "". */
std::string FindNoCase(const std::string& dir, const char* want)
{
    FindEntry find = { want, std::string() };
    SDL_EnumerateDirectory(dir.c_str(), FindEntryNoCase, &find);
    return find.found;
}

/* A path under dir: the name itself when dir is the working directory. */
std::string JoinPath(const std::string& dir, const std::string& name)
{
    if (dir.empty() || dir == ".") return name;
    if (dir.back() == '/' || dir.back() == '\\') return dir + name;
    return dir + "/" + name;
}

/* The file of the disc's track (1-based), or "" when there is none. The
 * Music folder is looked for in the game's folder (library/game_folder.h):
 * the working directory is not it on iOS. */
std::string TrackPath(int track)
{
    if (track < 1 || track > 99) return std::string();
    const std::string base = game_folder_get();
    const std::string music = FindNoCase(base, "Music");
    if (music.empty()) return std::string();
    const std::string dir = JoinPath(base, music);
    static const char* const kExtensions[] = { "ogg", "flac", "mp3", "wav" };
    for (const char* extension : kExtensions) {
        char name[32];
        snprintf(name, sizeof(name), "Track%02d.%s", track, extension);
        std::string file = FindNoCase(dir, name);
        if (!file.empty()) return dir + "/" + file;
    }
    return std::string();
}

/* [divergence:mm-music] Manic Miners keeps its music as named files in
 * folders, not as numbered disc tracks. When MM/sound/Music (or
 * Data/MM/sound/Music) exists, the music is played from the audio files
 * (.ogg, .flac, .mp3, .wav) found anywhere under it and in the Music folder:
 * a shuffled deck, each file once before any repeats, one file for each time
 * the game starts a track (a track ends with its file: see FeedCd). A file named
 * playlist.txt in that folder narrows it: one file or folder per line,
 * relative to the folder (blank lines and lines starting # or ; are
 * ignored). */
bool IsAudioFile(const std::string& name)
{
    const size_t dot = name.rfind('.');
    if (dot == std::string::npos) return false;
    const char* extension = name.c_str() + dot + 1;
    return SDL_strcasecmp(extension, "ogg") == 0 || SDL_strcasecmp(extension, "flac") == 0 ||
           SDL_strcasecmp(extension, "mp3") == 0 || SDL_strcasecmp(extension, "wav") == 0;
}

bool IsDirectoryPath(const std::string& path)
{
    SDL_PathInfo info;
    return SDL_GetPathInfo(path.c_str(), &info) && info.type == SDL_PATHTYPE_DIRECTORY;
}

bool IsFilePath(const std::string& path)
{
    SDL_PathInfo info;
    return SDL_GetPathInfo(path.c_str(), &info) && info.type == SDL_PATHTYPE_FILE;
}

SDL_EnumerationResult SDLCALL CollectNames(void* userdata, const char* dirname, const char* fname)
{
    (void)dirname;
    static_cast<std::vector<std::string>*>(userdata)->push_back(fname);
    return SDL_ENUM_CONTINUE;
}

/* Every audio file under dir, in name order. */
void CollectAudio(const std::string& dir, int depth, std::vector<std::string>& out)
{
    if (depth > 8) return;
    std::vector<std::string> names;
    SDL_EnumerateDirectory(dir.c_str(), CollectNames, &names);
    std::sort(names.begin(), names.end(), [](const std::string& a, const std::string& b) {
        return SDL_strcasecmp(a.c_str(), b.c_str()) < 0;
    });
    for (const std::string& name : names) {
        const std::string path = dir + "/" + name;
        if (IsDirectoryPath(path)) CollectAudio(path, depth + 1, out);
        else if (IsAudioFile(name)) out.push_back(path);
    }
}

/* MM/sound/Music, or Data/MM/sound/Music, in the game's folder, matched
 * without case; "" if neither. */
std::string MusicFolder()
{
    const std::string base = game_folder_get();
    std::vector<std::string> roots = { base };
    const std::string data = FindNoCase(base, "Data");
    if (!data.empty()) roots.push_back(JoinPath(base, data));
    static const char* const kParts[] = { "MM", "sound", "Music" };
    for (const std::string& root : roots) {
        std::string dir = root;
        bool found = true;
        for (const char* part : kParts) {
            const std::string entry = FindNoCase(dir, part);
            if (entry.empty()) {
                found = false;
                break;
            }
            dir = JoinPath(dir, entry);
        }
        if (found && IsDirectoryPath(dir)) return dir;
    }
    return std::string();
}

/* A path made of names matched without case, under dir: "" when one is missing. */
std::string ResolveNoCase(const std::string& dir, const std::string& relative)
{
    std::string path = dir;
    size_t start = 0;
    while (start < relative.size()) {
        size_t end = relative.find('/', start);
        if (end == std::string::npos) end = relative.size();
        const std::string part = relative.substr(start, end - start);
        start = end + 1;
        if (part.empty() || part == ".") continue;
        const std::string entry = FindNoCase(path, part.c_str());
        if (entry.empty()) return std::string();
        path += "/" + entry;
    }
    return path;
}

std::vector<std::string> LoadMusicPool()
{
    std::vector<std::string> pool;
    const std::string root = MusicFolder();
    if (root.empty()) return pool;

    const std::string playlistName = FindNoCase(root, "playlist.txt");
    size_t manicMiners = 0;
    if (playlistName.empty()) {
        CollectAudio(root, 0, pool);
    } else {
        size_t size = 0;
        void* data = SDL_LoadFile((root + "/" + playlistName).c_str(), &size);
        std::string text = data ? std::string(static_cast<const char*>(data), size) : std::string();
        SDL_free(data);
        size_t start = 0;
        while (start <= text.size()) {
            size_t end = text.find('\n', start);
            if (end == std::string::npos) end = text.size();
            std::string line = text.substr(start, end - start);
            start = end + 1;
            while (!line.empty() && (line.back() == '\r' || line.back() == ' ' || line.back() == '\t')) line.pop_back();
            size_t first = line.find_first_not_of(" \t");
            if (first == std::string::npos || line[first] == '#' || line[first] == ';') continue;
            line = line.substr(first);
            std::replace(line.begin(), line.end(), '\\', '/');
            const std::string path = ResolveNoCase(root, line);
            if (path.empty()) {
                SDL_LogWarn(SDL_LOG_CATEGORY_AUDIO, "music: playlist.txt names \"%s\", which is not in %s", line.c_str(),
                            root.c_str());
            } else if (IsDirectoryPath(path)) {
                CollectAudio(path, 0, pool);
            } else if (IsFilePath(path) && IsAudioFile(path)) {
                pool.push_back(path);
            }
        }
    }
    manicMiners = pool.size();
    /* The game's own tracks, the audio files in Music (Track02.ogg and the
     * like), shuffle in with them. */
    const std::string base = game_folder_get();
    const std::string music = FindNoCase(base, "Music");
    if (!music.empty() && IsDirectoryPath(JoinPath(base, music))) CollectAudio(JoinPath(base, music), 0, pool);
    SDL_Log("[assets] music: %d files from %s%s, %d from Music, shuffled together", (int)manicMiners, root.c_str(),
            playlistName.empty() ? "" : " (playlist.txt)", (int)(pool.size() - manicMiners));
    return pool;
}

struct MusicDeck {
    bool loaded = false;
    std::vector<std::string> pool;
    std::vector<size_t> order;
    size_t next = 0;
    std::mt19937 random;
};

MusicDeck s_deck;

/* Reads the pool once. Called from "open cdaudio", before anything plays. */
const std::vector<std::string>& MusicPool()
{
    if (!s_deck.loaded) {
        s_deck.loaded = true;
        s_deck.pool = LoadMusicPool();
        s_deck.random.seed((unsigned)SDL_GetTicksNS());
    }
    return s_deck.pool;
}

/* The next file of the shuffled deck, "" when there are none. Under the
 * stream's lock. */
std::string NextMusicFile()
{
    const std::vector<std::string>& pool = MusicPool();
    if (pool.empty()) return std::string();
    if (s_deck.next >= s_deck.order.size()) {
        const size_t last = s_deck.order.empty() ? pool.size() : s_deck.order.back();
        s_deck.order.resize(pool.size());
        for (size_t i = 0; i < pool.size(); i++) s_deck.order[i] = i;
        std::shuffle(s_deck.order.begin(), s_deck.order.end(), s_deck.random);
        /* Not the file that just played, first. */
        if (pool.size() > 1 && s_deck.order.front() == last) std::swap(s_deck.order.front(), s_deck.order.back());
        s_deck.next = 0;
    }
    return pool[s_deck.order[s_deck.next++]];
}

bool AnyTrack()
{
    /* Called as the disc is opened: the music folder is read afresh. */
    s_deck = MusicDeck();
    for (int track = 1; track <= 99; track++) {
        if (!TrackPath(track).empty()) return true;
    }
    return !MusicPool().empty();
}

/* Under the stream's lock: start decoding track, or stop when it has no
 * file. */
bool StartTrack(int track)
{
    if (s_cd.decoding) {
        ma_decoder_uninit(&s_cd.decoder);
        s_cd.decoding = false;
    }
    /* With Manic Miners' music in MM/sound/Music, every track the game starts
     * is the next file of the shuffled deck of that and the Music folder
     * ([divergence:mm-music]); a file that will not decode is passed over.
     * Without it, the disc's own TrackNN files, by number. */
    const bool fromDeck = !MusicPool().empty();
    std::string path = fromDeck ? std::string() : TrackPath(track);
    size_t attempts = fromDeck ? MusicPool().size() : 1;
    while (attempts > 0) {
        if (fromDeck) path = NextMusicFile();
        if (path.empty()) return false;
        ma_decoder_config config = ma_decoder_config_init(ma_format_s16, kCdChannels, kCdRate);
        if (ma_decoder_init_file(path.c_str(), &config, &s_cd.decoder) == MA_SUCCESS) {
            s_cd.decoding = true;
            s_cd.frames = 0;
            s_cd.track = track;
            SDL_Log("[assets] music: track %d -> %s", track, path.c_str());
            return true;
        }
        SDL_LogWarn(SDL_LOG_CATEGORY_AUDIO, "cdaudio: cannot decode %s", path.c_str());
        attempts--;
    }
    return false;
}

/* The stream's get callback: decode on, and at a track's end go on to the
 * next track, as a disc plays "from" a track to its end. */
void SDLCALL FeedCd(void* userdata, SDL_AudioStream* stream, int additional,
                    int total)
{
    (void)userdata;
    (void)total;
    Sint16 frames[4096 * kCdChannels];
    const int frameBytes = (int)sizeof(Sint16) * kCdChannels;
    while (additional > 0 && s_cd.playing) {
        if (!s_cd.decoding) {
            s_cd.playing = false;
            break;
        }
        ma_uint64 want = (ma_uint64)std::min(4096, (additional + frameBytes - 1) / frameBytes);
        ma_uint64 got = 0;
        ma_result result = ma_decoder_read_pcm_frames(&s_cd.decoder, frames, want, &got);
        s_cd.frames += got;
        if (got > 0) {
            /* The mixer's fader, as the CD drive's analogue line was. */
            for (int c = 0; c < kCdChannels; c++) {
                DWORD fader = s_cdFader[c].load(std::memory_order_relaxed);
                if (fader >= 0xffff) continue;
                float gain = audio_sdl_detail::GainOfFader(fader);
                for (ma_uint64 i = 0; i < got; i++) {
                    Sint16& sample = frames[i * kCdChannels + c];
                    sample = (Sint16)lrintf((float)sample * gain);
                }
            }
            SDL_PutAudioStreamData(stream, frames, (int)got * frameBytes);
            additional -= (int)got * frameBytes;
        }
        if (got < want || result != MA_SUCCESS) {
            /* [divergence:cd-track-end] The disc stops at the end of the track
             * it was asked to play, as one with no track after it does. A disc
             * runs on into the next track, and the game, which polls for the
             * track's end (media_cd_audio_track_completion_poll) and then plays
             * another of its own choosing, would play the start of the next
             * file first: a second of an unrelated track. The current track
             * becomes the next number, which is what the poll looks for. */
            SDL_Log("[assets] music: track %d ended after %.1f s", s_cd.track,
                    (double)s_cd.frames / (double)kCdRate);
            ma_decoder_uninit(&s_cd.decoder);
            s_cd.decoding = false;
            s_cd.track++;
            s_cd.playing = false;
            SDL_FlushAudioStream(stream);
        }
    }
}

bool OpenCdStream()
{
    if (s_cd.stream) return true;
    if (!SDL_WasInit(SDL_INIT_AUDIO) && !SDL_InitSubSystem(SDL_INIT_AUDIO)) return false;
    SDL_AudioSpec spec = { SDL_AUDIO_S16, kCdChannels, kCdRate };
    /* A logical device of its own: the DirectSound primary buffer's volume
     * does not reach the CD, as on Windows. */
    s_cd.device = SDL_OpenAudioDevice(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, NULL);
    if (s_cd.device == 0) return false;
    s_cd.stream = SDL_CreateAudioStream(&spec, &spec);
    if (!s_cd.stream) {
        SDL_CloseAudioDevice(s_cd.device);
        s_cd.device = 0;
        return false;
    }
    SDL_SetAudioStreamGetCallback(s_cd.stream, FeedCd, NULL);
    SDL_BindAudioStream(s_cd.device, s_cd.stream);
    return true;
}

void StopCd()
{
    if (!s_cd.stream) return;
    SDL_LockAudioStream(s_cd.stream);
    if (s_cd.playing) SDL_Log("[assets] music: track %d stopped after %.1f s", s_cd.track, (double)s_cd.frames / (double)kCdRate);
    s_cd.playing = false;
    if (s_cd.decoding) {
        ma_decoder_uninit(&s_cd.decoder);
        s_cd.decoding = false;
    }
    SDL_ClearAudioStream(s_cd.stream);
    SDL_UnlockAudioStream(s_cd.stream);
}

void SetResult(LPSTR result, UINT capacity, const char* text)
{
    if (result && capacity) SDL_strlcpy(result, text, capacity);
}

} // namespace

extern "C" {

MCIERROR audio_mci_send_string(LPCSTR command, LPSTR result, UINT capacity,
                               HWND callback)
{
    (void)callback;
    SetResult(result, capacity, "");
    if (!command) return kMciErrUnrecognizedCommand;

    char verb[32] = "", device[32] = "", rest[64] = "";
    int number = 0;
    sscanf(command, "%31s %31s %63[^\n]", verb, device, rest);
    if (SDL_strcasecmp(device, "cdaudio") != 0) return kMciErrInvalidDeviceName;

    if (SDL_strcasecmp(verb, "open") == 0) {
        /* No track files: no disc in the drive. */
        if (!AnyTrack() || !OpenCdStream()) return kMciErrDeviceNotReady;
        s_cd.open = true;
        return 0;
    }
    if (!s_cd.open) return kMciErrInvalidDeviceName;

    if (SDL_strcasecmp(verb, "set") == 0) {
        return SDL_strcasecmp(rest, "time format tmsf") == 0 ? 0 : kMciErrUnrecognizedCommand;
    }
    if (SDL_strcasecmp(verb, "play") == 0) {
        if (sscanf(rest, "from %d", &number) != 1) return kMciErrUnrecognizedCommand;
        SDL_LockAudioStream(s_cd.stream);
        bool started = StartTrack(number);
        s_cd.playing = started;
        SDL_ClearAudioStream(s_cd.stream);
        SDL_UnlockAudioStream(s_cd.stream);
        return started ? 0 : kMciErrOutOfRange;
    }
    if (SDL_strcasecmp(verb, "status") == 0) {
        char text[16];
        SDL_LockAudioStream(s_cd.stream);
        bool playing = s_cd.playing || SDL_GetAudioStreamQueued(s_cd.stream) > 0;
        int track = s_cd.track;
        SDL_UnlockAudioStream(s_cd.stream);
        if (SDL_strcasecmp(rest, "mode") == 0) {
            SetResult(result, capacity, playing ? "playing" : "stopped");
            return 0;
        }
        if (SDL_strcasecmp(rest, "current track") == 0) {
            snprintf(text, sizeof(text), "%d", track);
            SetResult(result, capacity, text);
            return 0;
        }
        return kMciErrUnrecognizedCommand;
    }
    if (SDL_strcasecmp(verb, "stop") == 0) {
        StopCd();
        return 0;
    }
    if (SDL_strcasecmp(verb, "close") == 0) {
        StopCd();
        s_cd.open = false;
        return 0;
    }
    return kMciErrUnrecognizedCommand;
}

BOOL audio_mci_get_error_string(MCIERROR error, LPSTR text, UINT capacity)
{
    if (!text || !capacity) return FALSE;
    const char* message;
    switch (error) {
    case kMciErrUnrecognizedCommand: message = "The specified command was not recognized."; break;
    case kMciErrInvalidDeviceName: message = "The specified device is not open or is not recognized by MCI."; break;
    case kMciErrDeviceNotReady: message = "The device is not ready."; break;
    case kMciErrOutOfRange: message = "The specified parameter is out of range for the specified command."; break;
    default: snprintf(text, capacity, "MCI error %u", (unsigned)error); return error != 0;
    }
    SDL_strlcpy(text, message, capacity);
    return TRUE;
}

} /* extern "C" */

/* --- mixer ------------------------------------------------------------------ */

struct HMIXER__ {
    int unused;
};

namespace {

/* mmsystem.h's codes and the lines' types. */
const MMRESULT kMmsyserrBadDeviceId = 2;
const MMRESULT kMmsyserrInvalFlag = 10;
const MMRESULT kMmsyserrInvalParam = 11;
const MMRESULT kMixerrInvalLine = 1024;
const MMRESULT kMixerrInvalControl = 1025;
const DWORD kComponentDstSpeakers = 4;
const DWORD kLineActive = 1;
const DWORD kLineSource = 0x80000000;

/* The line and control IDs. */
const DWORD kSpeakersLineId = 0xffff0000;
const DWORD kCdLineId = 0;
const DWORD kCdVolumeControlId = 1;

HMIXER__ s_mixer;

bool IsMixer(HMIXEROBJ mixer)
{
    return reinterpret_cast<void*>(mixer) == static_cast<void*>(&s_mixer);
}

} // namespace

extern "C" {

UINT audio_mixer_get_num_devs(void)
{
    return 1;
}

MMRESULT audio_mixer_open(HMIXER* mixer, UINT device, DWORD_PTR callback,
                          DWORD_PTR instance, DWORD flags)
{
    (void)callback;
    (void)instance;
    if (!mixer) return kMmsyserrInvalParam;
    *mixer = NULL;
    if (device != 0) return kMmsyserrBadDeviceId;
    if (flags != 0) return kMmsyserrInvalFlag; /* no callbacks */
    *mixer = &s_mixer;
    return MMSYSERR_NOERROR;
}

MMRESULT audio_mixer_close(HMIXER mixer)
{
    return mixer == &s_mixer ? MMSYSERR_NOERROR : MMSYSERR_INVALHANDLE;
}

MMRESULT audio_mixer_get_dev_caps(UINT_PTR device, MIXERCAPSA* caps, UINT size)
{
    if (device != 0) return kMmsyserrBadDeviceId;
    if (!caps || size < sizeof(MIXERCAPSA)) return kMmsyserrInvalParam;
    memset(caps, 0, sizeof(*caps));
    SDL_strlcpy(caps->szPname, "SDL audio", sizeof(caps->szPname));
    caps->cDestinations = 1;
    return MMSYSERR_NOERROR;
}

MMRESULT audio_mixer_get_line_info(HMIXEROBJ mixer, MIXERLINEA* line, DWORD flags)
{
    if (!IsMixer(mixer)) return MMSYSERR_INVALHANDLE;
    if (!line || line->cbStruct < sizeof(MIXERLINEA)) return kMmsyserrInvalParam;
    if (line->dwDestination != 0) return kMixerrInvalLine;
    DWORD destination = line->dwDestination;
    DWORD source = line->dwSource;
    if (flags == MIXER_GETLINEINFOF_DESTINATION) {
        memset(line, 0, sizeof(*line));
        line->cbStruct = sizeof(*line);
        line->dwDestination = destination;
        line->dwLineID = kSpeakersLineId;
        line->fdwLine = kLineActive;
        line->dwComponentType = kComponentDstSpeakers;
        line->cChannels = kCdChannels;
        line->cConnections = 1;
        line->cControls = 0;
        SDL_strlcpy(line->szShortName, "Speakers", sizeof(line->szShortName));
        SDL_strlcpy(line->szName, "Speakers", sizeof(line->szName));
        return MMSYSERR_NOERROR;
    }
    if (flags == MIXER_GETLINEINFOF_SOURCE) {
        if (source != 0) return kMixerrInvalLine;
        memset(line, 0, sizeof(*line));
        line->cbStruct = sizeof(*line);
        line->dwDestination = destination;
        line->dwSource = source;
        line->dwLineID = kCdLineId;
        line->fdwLine = kLineActive | kLineSource;
        line->dwComponentType = MIXERLINE_COMPONENTTYPE_SRC_COMPACTDISC;
        line->cChannels = kCdChannels;
        line->cConnections = 0;
        line->cControls = 1;
        SDL_strlcpy(line->szShortName, "CD Audio", sizeof(line->szShortName));
        SDL_strlcpy(line->szName, "CD Audio", sizeof(line->szName));
        return MMSYSERR_NOERROR;
    }
    return kMmsyserrInvalFlag;
}

MMRESULT audio_mixer_get_line_controls(HMIXEROBJ mixer, MIXERLINECONTROLSA* controls,
                                       DWORD flags)
{
    if (!IsMixer(mixer)) return MMSYSERR_INVALHANDLE;
    if (flags != MIXER_GETLINECONTROLSF_ALL) return kMmsyserrInvalFlag;
    if (!controls || controls->cbStruct < sizeof(MIXERLINECONTROLSA)) return kMmsyserrInvalParam;
    if (controls->dwLineID != kCdLineId) return kMixerrInvalLine;
    if (controls->cControls != 1 || controls->cbmxctrl < sizeof(MIXERCONTROLA) ||
        !controls->pamxctrl) {
        return kMmsyserrInvalParam;
    }
    MIXERCONTROLA* control = controls->pamxctrl;
    memset(control, 0, sizeof(*control));
    control->cbStruct = sizeof(*control);
    control->dwControlID = kCdVolumeControlId;
    control->dwControlType = MIXERCONTROL_CONTROLTYPE_VOLUME;
    SDL_strlcpy(control->szShortName, "Volume", sizeof(control->szShortName));
    SDL_strlcpy(control->szName, "CD Audio Volume", sizeof(control->szName));
    control->Bounds.dwMinimum = 0;
    control->Bounds.dwMaximum = 0xffff;
    control->Metrics[0] = 0xffff; /* cSteps */
    return MMSYSERR_NOERROR;
}

MMRESULT audio_mixer_get_control_details(HMIXEROBJ mixer, MIXERCONTROLDETAILS* details,
                                         DWORD flags)
{
    if (!IsMixer(mixer)) return MMSYSERR_INVALHANDLE;
    if (flags != MIXER_GETCONTROLDETAILSF_VALUE) return kMmsyserrInvalFlag;
    if (!details || details->cbStruct < sizeof(MIXERCONTROLDETAILS)) return kMmsyserrInvalParam;
    if (details->dwControlID != kCdVolumeControlId) return kMixerrInvalControl;
    if (details->cbDetails != sizeof(DWORD) || !details->paDetails ||
        details->cChannels < 1 || details->cChannels > kCdChannels || details->cMultipleItems != 0) {
        return kMmsyserrInvalParam;
    }
    DWORD* values = static_cast<DWORD*>(details->paDetails);
    if (details->cChannels == 1) {
        /* The uniform value: the louder channel's. */
        values[0] = std::max(s_cdFader[0].load(), s_cdFader[1].load());
    } else {
        for (int c = 0; c < kCdChannels; c++) values[c] = s_cdFader[c].load();
    }
    return MMSYSERR_NOERROR;
}

MMRESULT audio_mixer_set_control_details(HMIXEROBJ mixer, MIXERCONTROLDETAILS* details,
                                         DWORD flags)
{
    if (!IsMixer(mixer)) return MMSYSERR_INVALHANDLE;
    if (flags != MIXER_SETCONTROLDETAILSF_VALUE) return kMmsyserrInvalFlag;
    if (!details || details->cbStruct < sizeof(MIXERCONTROLDETAILS)) return kMmsyserrInvalParam;
    if (details->dwControlID != kCdVolumeControlId) return kMixerrInvalControl;
    if (details->cbDetails != sizeof(DWORD) || !details->paDetails ||
        details->cChannels < 1 || details->cChannels > kCdChannels || details->cMultipleItems != 0) {
        return kMmsyserrInvalParam;
    }
    const DWORD* values = static_cast<const DWORD*>(details->paDetails);
    for (int c = 0; c < kCdChannels; c++) {
        DWORD value = values[details->cChannels == 1 ? 0 : c];
        s_cdFader[c].store(std::min<DWORD>(value, 0xffff));
    }
    return MMSYSERR_NOERROR;
}

} /* extern "C" */

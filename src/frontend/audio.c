/*
 * Audio output through SDL3.
 */
#include "frontend/audio.h"

#include <SDL3/SDL.h>

#include "base/log.h"

#define LOG_TAG "audio"

enum {
    TARGET_MS = 80,  /* sound kept queued */
    CLEAR_FACTOR = 4 /* a queue this many times the target is emptied */
};

static const double k_speed_range = 0.003; /* largest playback speed adjustment */
static const double k_smoothing = 0.05;    /* weight of the newest queue length */

struct v2_audio {
    SDL_AudioStream *stream;
    int rate;
    int frame_bytes;
    int target; /* frames */
    double average;
    bool started;
    uint64_t queued_frames;
    uint64_t dropped_frames;
    unsigned clears;
    unsigned underruns;
};

v2_audio *v2_audio_open(int rate, int channels, float volume)
{
    SDL_AudioSpec spec;
    SDL_AudioSpec device_spec;
    int device_frames = 0;
    v2_audio *a;

    if (!SDL_InitSubSystem(SDL_INIT_AUDIO)) {
        V2_LOGW(LOG_TAG, "no sound: SDL audio unavailable (%s)", SDL_GetError());
        return NULL;
    }
    a = SDL_calloc(1, sizeof *a);
    if (a == NULL) {
        SDL_QuitSubSystem(SDL_INIT_AUDIO);
        return NULL;
    }
    spec.format = SDL_AUDIO_S16;
    spec.channels = channels;
    spec.freq = rate;
    a->stream = SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &spec, NULL, NULL);
    if (a->stream == NULL) {
        V2_LOGW(LOG_TAG, "no sound: no audio output device (%s)", SDL_GetError());
        SDL_free(a);
        SDL_QuitSubSystem(SDL_INIT_AUDIO);
        return NULL;
    }
    a->rate = rate;
    a->frame_bytes = channels * 2;
    a->target = rate * TARGET_MS / 1000;
    a->average = a->target;
    SDL_SetAudioStreamGain(a->stream, volume);
    {
        const SDL_AudioDeviceID device = SDL_GetAudioStreamDevice(a->stream);
        const char *name = SDL_GetAudioDeviceName(device);

        if (SDL_GetAudioDeviceFormat(device, &device_spec, &device_frames)) {
            V2_LOGI(LOG_TAG,
                    "output: %s (driver %s), %d Hz %d channels, %d-frame buffer; sound at %d Hz, "
                    "%d ms queued, volume %.0f %%",
                    name != NULL ? name : "default device", SDL_GetCurrentAudioDriver(),
                    device_spec.freq, device_spec.channels, device_frames, rate, (int)TARGET_MS,
                    volume * 100.0);
        }
    }
    return a;
}

void v2_audio_close(v2_audio *a)
{
    if (a == NULL) {
        return;
    }
    V2_LOGI(LOG_TAG,
            "%.1f s of sound queued, %.1f s dropped while fast-forwarding, queue emptied %u "
            "times, %u underruns",
            (double)a->queued_frames / a->rate, (double)a->dropped_frames / a->rate, a->clears,
            a->underruns);
    SDL_DestroyAudioStream(a->stream);
    SDL_free(a);
    SDL_QuitSubSystem(SDL_INIT_AUDIO);
}

void v2_audio_pause(v2_audio *a)
{
    if (a == NULL || !a->started) {
        return;
    }
    SDL_PauseAudioStreamDevice(a->stream);
    SDL_ClearAudioStream(a->stream);
    a->started = false;
    a->average = a->target;
}

void v2_audio_set_volume(v2_audio *a, float volume)
{
    if (a != NULL) {
        SDL_SetAudioStreamGain(a->stream, volume);
        V2_LOGI(LOG_TAG, "volume %.0f %%", volume * 100.0);
    }
}

void v2_audio_queue(v2_audio *a, const int16_t *samples, size_t frames, bool fast)
{
    int queued;
    double error;
    double speed;

    if (a == NULL || frames == 0) {
        return;
    }
    queued = SDL_GetAudioStreamQueued(a->stream);
    queued = queued > 0 ? queued / a->frame_bytes : 0;
    if (a->started && queued == 0 && !fast) {
        ++a->underruns;
    }
    if (queued > a->target * CLEAR_FACTOR) {
        /* The host stalled: start again from the newest sound. */
        SDL_ClearAudioStream(a->stream);
        ++a->clears;
        queued = 0;
    }
    if (fast && queued >= a->target) {
        a->dropped_frames += frames;
        return;
    }
    if (!SDL_PutAudioStreamData(a->stream, samples, (int)(frames * (size_t)a->frame_bytes))) {
        return;
    }
    a->queued_frames += frames;
    queued += (int)frames;
    if (!a->started && queued >= a->target) {
        SDL_ResumeAudioStreamDevice(a->stream);
        a->started = true;
    }
    /* Play a little faster when too much is queued, a little slower when too little. */
    a->average += (queued - a->average) * k_smoothing;
    error = (a->average - a->target) / a->target;
    speed = error * k_speed_range;
    if (speed > k_speed_range) {
        speed = k_speed_range;
    } else if (speed < -k_speed_range) {
        speed = -k_speed_range;
    }
    SDL_SetAudioStreamFrequencyRatio(a->stream, (float)(1.0 + speed));
}

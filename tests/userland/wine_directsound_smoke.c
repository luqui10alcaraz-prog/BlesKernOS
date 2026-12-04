/* Win32 DirectSound secondary-buffer playback through the classic Wine runtime. */
#define COBJMACROS
#define DIRECTSOUND_VERSION 0x0700
#include <windows.h>
#include <mmsystem.h>
#include <dsound.h>
#include <stdio.h>

enum { SAMPLE_RATE = 44100, TONE_PERIOD = 100, SAMPLE_COUNT = 22000 };

static void fill_tone(void *storage, DWORD bytes, DWORD *sample_index)
{
    short *samples = storage;
    for (DWORD i = 0; i < bytes / sizeof(*samples); ++i) {
        int phase = (int)(*sample_index % TONE_PERIOD);
        int triangle = phase < TONE_PERIOD / 2 ? phase : TONE_PERIOD - phase;
        samples[i] = (short)((triangle - TONE_PERIOD / 4) * 256);
        ++*sample_index;
    }
}

int main(void)
{
    HWND window = CreateWindowExA(0, "STATIC", "DirectSound playback probe",
                                  WS_OVERLAPPEDWINDOW, 0, 0, 200, 100,
                                  NULL, NULL, GetModuleHandleA(NULL), NULL);
    if (!window) {
        printf("[DIRECTSOUND] FAIL CreateWindow error=%lu\n", (unsigned long)GetLastError());
        return 1;
    }

    WAVEFORMATEX format = {WAVE_FORMAT_PCM, 1, SAMPLE_RATE, SAMPLE_RATE * 2, 2, 16, 0};
    DSBUFFERDESC description = {0};
    description.dwSize = sizeof(description);
    description.dwFlags = DSBCAPS_GLOBALFOCUS | DSBCAPS_GETCURRENTPOSITION2;
    description.dwBufferBytes = SAMPLE_COUNT * sizeof(short);
    description.lpwfxFormat = &format;
    IDirectSound *device = NULL;
    IDirectSoundBuffer *buffer = NULL;
    const char *operation = "DirectSoundCreate";
    HRESULT hr = DirectSoundCreate(NULL, &device, NULL);
    int result = 1;
    if (FAILED(hr)) goto finished;
    operation = "SetCooperativeLevel";
    hr = IDirectSound_SetCooperativeLevel(device, window, DSSCL_NORMAL);
    if (FAILED(hr)) goto finished;
    operation = "CreateSoundBuffer";
    hr = IDirectSound_CreateSoundBuffer(device, &description, &buffer, NULL);
    if (FAILED(hr)) goto finished;

    void *first = NULL, *second = NULL;
    DWORD first_bytes = 0, second_bytes = 0, sample_index = 0;
    operation = "Lock";
    hr = IDirectSoundBuffer_Lock(buffer, 0, description.dwBufferBytes,
                                 &first, &first_bytes, &second, &second_bytes, 0);
    if (FAILED(hr)) goto finished;
    fill_tone(first, first_bytes, &sample_index);
    fill_tone(second, second_bytes, &sample_index);
    operation = "Unlock";
    hr = IDirectSoundBuffer_Unlock(buffer, first, first_bytes, second, second_bytes);
    if (FAILED(hr)) goto finished;
    if (sample_index != SAMPLE_COUNT) {
        operation = "locked PCM length";
        hr = E_FAIL;
        goto finished;
    }
    operation = "Play";
    hr = IDirectSoundBuffer_Play(buffer, 0, 0, 0);
    if (FAILED(hr)) goto finished;

    DWORD started = GetTickCount(), advanced_cursor = 0;
    do {
        DWORD status = 0, cursor = 0;
        operation = "GetStatus";
        hr = IDirectSoundBuffer_GetStatus(buffer, &status);
        if (FAILED(hr)) goto finished;
        if (!(status & DSBSTATUS_PLAYING) && advanced_cursor) {
            printf("[DIRECTSOUND] PASS PCM playback completed, cursor=%lu\n", (unsigned long)advanced_cursor);
            result = 0;
            goto finished;
        }
        operation = "GetCurrentPosition";
        hr = IDirectSoundBuffer_GetCurrentPosition(buffer, &cursor, NULL);
        if (FAILED(hr)) goto finished;
        if ((status & DSBSTATUS_PLAYING) && cursor > advanced_cursor) advanced_cursor = cursor;
        Sleep(10);
    } while (GetTickCount() - started < 5000);
    operation = "play cursor or completion timeout";
    hr = E_FAIL;

finished:
    if (result) printf("[DIRECTSOUND] FAIL %s HRESULT=0x%08lx\n", operation, (unsigned long)hr);
    if (buffer) IDirectSoundBuffer_Release(buffer);
    if (device) IDirectSound_Release(device);
    DestroyWindow(window);
    return result;
}

/* Play a generated PCM WAV through waveOut or a looping DirectSound
 * secondary buffer. The WAV data is also used by the native probes. */
#define COBJMACROS
#include <windows.h>
#include <mmsystem.h>
#include <dsound.h>

typedef struct {
    DWORD riff, size, wave, fmt, fmt_size;
    WORD tag, channels;
    DWORD rate, bytes_per_second;
    WORD align, bits;
    DWORD data, data_size;
} pcm_wave;

#if defined(WINE_AUDIO_CONTROL) || defined(WINE_AUDIO_MIX)
#define AUDIO_REPETITIONS 2
#else
#define AUDIO_REPETITIONS 16
#endif

static void log_text(const char *text) {
    DWORD bytes = 0, length = 0;
    while (text[length]) ++length;
    WriteFile(GetStdHandle(STD_OUTPUT_HANDLE), text, length, &bytes, NULL);
}

#ifdef WINE_AUDIO_CONTROL
static BOOL position(HWAVEOUT out, WORD align, DWORD *frames) {
    MMTIME value = {0};
    value.wType = TIME_SAMPLES;
    if (waveOutGetPosition(out, &value, sizeof(value))) return FALSE;
    if (value.wType == TIME_BYTES) *frames = value.u.cb / align;
    else if (value.wType == TIME_SAMPLES) *frames = value.u.sample;
    else return FALSE;
    return TRUE;
}

static BOOL waveout_controls(HWAVEOUT out, WORD align) {
    DWORD before = 0, paused, later, saved, reduced;
    for (unsigned i = 0; i < 100 && !before; ++i) {
        Sleep(30);
        if (!position(out, align, &before)) break;
    }
    if (!before || waveOutPause(out) || !position(out, align, &paused)) {
        log_text("[AUDIO] QUALITY CONTROL waveOut initial position or pause failed\r\n");
        return FALSE;
    }
    Sleep(250);
    if (!position(out, align, &later) || paused != later || waveOutRestart(out)) {
        log_text("[AUDIO] QUALITY CONTROL waveOut paused position or restart failed\r\n");
        return FALSE;
    }
    log_text("[AUDIO] QUALITY CONTROL waveOut pause and restart\r\n");
    if (waveOutGetVolume(out, &saved) || waveOutSetVolume(out, 0x7fff7fff) ||
        waveOutGetVolume(out, &reduced) || reduced != 0x7fff7fff) {
        log_text("[AUDIO] QUALITY CONTROL waveOut volume failed\r\n");
        return FALSE;
    }
    Sleep(1000);
    if (waveOutSetVolume(out, saved)) return FALSE;
    log_text("[AUDIO] QUALITY CONTROL waveOut volume and restore\r\n");
    return TRUE;
}
#endif

static BOOL play_waveout(const WAVEFORMATEX *format, char *data, DWORD size) {
    HWAVEOUT out;
    WAVEHDR header = {0};
    if (waveOutOpen(&out, WAVE_MAPPER, format, 0, 0, CALLBACK_NULL)) return FALSE;
    header.lpData = data;
    header.dwBufferLength = size;
    header.dwFlags = WHDR_BEGINLOOP | WHDR_ENDLOOP;
    header.dwLoops = AUDIO_REPETITIONS;
    if (waveOutPrepareHeader(out, &header, sizeof(header)) ||
        waveOutWrite(out, &header, sizeof(header))) {
        waveOutClose(out);
        return FALSE;
    }
    DWORD start = GetTickCount();
#ifdef WINE_AUDIO_CONTROL
    BOOL controls = waveout_controls(out, format->nBlockAlign);
#else
    BOOL controls = TRUE;
#endif
    while (controls && !(header.dwFlags & WHDR_DONE) && GetTickCount() - start < 90000) Sleep(10);
    BOOL done = (header.dwFlags & WHDR_DONE) != 0;
    waveOutReset(out);
    waveOutUnprepareHeader(out, &header, sizeof(header));
    return waveOutClose(out) == MMSYSERR_NOERROR && done && controls;
}

/* channel is -1 for the whole WAV, or the one channel retained by a
 * secondary buffer during the stereo mixing test. */
static BOOL load_secondary(IDirectSoundBuffer *buffer, const BYTE *data,
                           DWORD size, int channel) {
    void *first, *second;
    DWORD one, two;
    if (FAILED(IDirectSoundBuffer_Lock(buffer, 0, size, &first, &one, &second, &two, 0))) return FALSE;
    for (DWORD i = 0; i < one; ++i)
        ((BYTE *)first)[i] = channel < 0 || (int)((i / 2) % 2) == channel ? data[i] : 0;
    for (DWORD i = 0; i < two; ++i)
        ((BYTE *)second)[i] = channel < 0 || (int)(((one + i) / 2) % 2) == channel ? data[one + i] : 0;
    return SUCCEEDED(IDirectSoundBuffer_Unlock(buffer, first, one, second, two));
}

static BOOL play_dsound(WAVEFORMATEX *format, const BYTE *data, DWORD size) {
    IDirectSound *ds;
    IDirectSoundBuffer *buffer = NULL;
#ifdef WINE_AUDIO_MIX
    IDirectSoundBuffer *right = NULL;
    int channel = 0;
    if (format->nChannels != 2 || format->wBitsPerSample != 16) return FALSE;
#else
    int channel = -1;
#endif
    DSBUFFERDESC desc = {0};
    BOOL ok = FALSE;
    if (FAILED(DirectSoundCreate(NULL, &ds, NULL))) return FALSE;
    if (FAILED(IDirectSound_SetCooperativeLevel(ds, GetDesktopWindow(), DSSCL_NORMAL))) goto done;
    desc.dwSize = sizeof(desc);
    desc.dwFlags = DSBCAPS_GLOBALFOCUS | DSBCAPS_CTRLVOLUME;
    desc.dwBufferBytes = size;
    desc.lpwfxFormat = format;
    if (FAILED(IDirectSound_CreateSoundBuffer(ds, &desc, &buffer, NULL)) ||
        !load_secondary(buffer, data, size, channel)) goto done;
#ifdef WINE_AUDIO_MIX
    if (FAILED(IDirectSound_CreateSoundBuffer(ds, &desc, &right, NULL)) ||
        !load_secondary(right, data, size, 1) ||
        FAILED(IDirectSoundBuffer_Play(right, 0, 0, DSBPLAY_LOOPING))) goto done;
#endif
    if (FAILED(IDirectSoundBuffer_Play(buffer, 0, 0, DSBPLAY_LOOPING))) goto done;
    ok = TRUE;
    DWORD start = GetTickCount();
#ifdef WINE_AUDIO_CONTROL
    unsigned volume_step = 0;
#endif
    while (GetTickCount() - start < AUDIO_REPETITIONS * 4000) {
        DWORD status;
        Sleep(100);
        if (FAILED(IDirectSoundBuffer_GetStatus(buffer, &status)) ||
            !(status & DSBSTATUS_PLAYING)) {
            ok = FALSE;
            break;
        }
#ifdef WINE_AUDIO_MIX
        if (FAILED(IDirectSoundBuffer_GetStatus(right, &status)) ||
            !(status & DSBSTATUS_PLAYING)) {
            ok = FALSE;
            break;
        }
#endif
#ifdef WINE_AUDIO_CONTROL
        if (volume_step < 2 && GetTickCount() - start >= (volume_step + 1) * 1000) {
            LONG volume = volume_step ? DSBVOLUME_MAX : -600, actual;
            if (FAILED(IDirectSoundBuffer_SetVolume(buffer, volume)) ||
                FAILED(IDirectSoundBuffer_GetVolume(buffer, &actual)) || actual != volume) {
                ok = FALSE;
                break;
            }
            ++volume_step;
            log_text("[AUDIO] QUALITY CONTROL DirectSound volume\r\n");
        }
#endif
    }
    if (FAILED(IDirectSoundBuffer_Stop(buffer))) ok = FALSE;
done:
#ifdef WINE_AUDIO_MIX
    if (right) {
        if (FAILED(IDirectSoundBuffer_Stop(right))) ok = FALSE;
        IDirectSoundBuffer_Release(right);
    }
#endif
    if (buffer) IDirectSoundBuffer_Release(buffer);
    IDirectSound_Release(ds);
    return ok;
}

void __stdcall audio_main(void) {
    static BYTE payload[48000 * 4 * 4];
    pcm_wave wav;
    DWORD bytes;
    HANDLE input = CreateFileA("Z:\\SYSTEM\\TEST\\QUALITY.WAV", GENERIC_READ,
                               FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
    if (input == INVALID_HANDLE_VALUE ||
        !ReadFile(input, &wav, sizeof(wav), &bytes, NULL) || bytes != sizeof(wav) ||
        wav.riff != 0x46464952 || wav.wave != 0x45564157 || wav.fmt != 0x20746d66 ||
        wav.fmt_size != 16 || wav.tag != WAVE_FORMAT_PCM || wav.data != 0x61746164 ||
        (wav.channels != 1 && wav.channels != 2) ||
        (wav.bits != 8 && wav.bits != 16) || wav.align != wav.channels * (wav.bits / 8) ||
        !wav.rate || wav.bytes_per_second != wav.rate * wav.align ||
        !wav.data_size || wav.data_size % wav.align ||
        wav.data_size > sizeof(payload) ||
        !ReadFile(input, payload, wav.data_size, &bytes, NULL) || bytes != wav.data_size) {
        log_text("[AUDIO] FAIL read WAV\r\n");
        ExitProcess(1);
    }
    CloseHandle(input);
    WAVEFORMATEX format = {WAVE_FORMAT_PCM, wav.channels, wav.rate,
                           wav.bytes_per_second, wav.align, wav.bits, 0};
    log_text("[AUDIO] QUALITY start\r\n");
#ifdef WINE_AUDIO_DSOUND
    BOOL ok = play_dsound(&format, payload, bytes);
#else
    BOOL ok = play_waveout(&format, (char *)payload, bytes);
#endif
    log_text(ok ? "[AUDIO] QUALITY PASS playback completed\r\n" :
                  "[AUDIO] FAIL quality playback API\r\n");
    ExitProcess(ok ? 0 : 2);
}

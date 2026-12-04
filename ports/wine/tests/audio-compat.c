/* Small Win32 playback probe, without CRT dependencies.
 * i686-w64-mingw32-gcc -Os -fno-builtin -nostdlib -Wl,-e,_audio_main@0
 *   audio-compat.c -o audio.exe -lkernel32 -ladvapi32 -lwinmm */
#include <windows.h>
#include <mmsystem.h>
#ifndef BK_AUDIO_PAUSE_PROBE
#define BK_AUDIO_PAUSE_PROBE 0
#endif
static void log_text(const char *s) {
    DWORD written,n=0;while(s[n])++n;
    WriteFile(GetStdHandle(STD_OUTPUT_HANDLE),s,n,&written,NULL);
}
static void log_number(const char *label,DWORD value) {
    char digits[16];unsigned i=0;log_text(label);
    do{digits[i++]=(char)('0'+value%10);value/=10;}while(value);
    while(i){char c[2]={digits[--i],0};log_text(c);}log_text("\r\n");
}
#if BK_AUDIO_PAUSE_PROBE
static BOOL position_samples(HWAVEOUT output, DWORD *samples) {
    MMTIME position={0};
    position.wType=TIME_SAMPLES;
    if(waveOutGetPosition(output,&position,sizeof(position)))return FALSE;
    switch(position.wType) {
    case TIME_SAMPLES: *samples=position.u.sample;return TRUE;
    case TIME_BYTES: *samples=position.u.cb;return TRUE; /* Mono 8-bit PCM. */
    default: return FALSE;
    }
}
#endif
void __stdcall audio_main(void) {
    WAVEFORMATEX format={WAVE_FORMAT_PCM,1,11025,11025,1,8,0};
    HWAVEOUT output;MMRESULT result;
    static unsigned char samples[BK_AUDIO_PAUSE_PROBE?22050:5512];
    WAVEHDR header={0};
    HKEY key;char driver[64]={0};DWORD bytes=sizeof(driver);
    if(!RegOpenKeyExA(HKEY_CURRENT_USER,"Software\\Wine\\Drivers",0,KEY_READ,&key)) {
        RegQueryValueExA(key,"Audio",NULL,NULL,(BYTE *)driver,&bytes);RegCloseKey(key);
    }
    /* Force this backend in the disposable test prefix, independently of theme import. */
    if(!RegCreateKeyExA(HKEY_CURRENT_USER,"Software\\Wine\\Drivers",0,NULL,0,
                       KEY_SET_VALUE,NULL,&key,NULL)) {
        RegSetValueExA(key,"Audio",0,REG_SZ,(const BYTE *)"oss",4);RegCloseKey(key);
    }
    log_text("[AUDIO] configured driver=");log_text(driver);log_text("\r\n");
    HMODULE module=LoadLibraryA("wineoss.drv");
    log_number("[AUDIO] driver load error=",module?0:GetLastError());
    log_number("[AUDIO] waveOut devices=",waveOutGetNumDevs());
    result=waveOutOpen(&output,WAVE_MAPPER,&format,0,0,CALLBACK_NULL);
    if(result){log_number("[AUDIO] FAIL open=",result);ExitProcess(1);}
    for(unsigned i=0;i<sizeof(samples);++i)samples[i]=(i%25)<12?160:96;
    header.lpData=(char *)samples;header.dwBufferLength=sizeof(samples);
    result=waveOutPrepareHeader(output,&header,sizeof(header));
    if(!result)result=waveOutWrite(output,&header,sizeof(header));
    if(result){log_number("[AUDIO] FAIL submit=",result);waveOutReset(output);waveOutClose(output);ExitProcess(2);}
    unsigned wait;
    int exit_code=0;
#if BK_AUDIO_PAUSE_PROBE
    DWORD before=0,paused=0,after=0;
    for(wait=0;wait<100 && !before;++wait) {
        Sleep(10);
        if(!position_samples(output,&before))break;
    }
    if(!before || (header.dwFlags&WHDR_DONE) || waveOutPause(output) ||
       !position_samples(output,&paused)) {
        log_text("[AUDIO] FAIL pause or position\r\n");
        exit_code=4;
    } else {
        Sleep(250);
        if(!position_samples(output,&after) || after!=paused ||
           (header.dwFlags&WHDR_DONE) || waveOutRestart(output)) {
            log_number("[AUDIO] paused sample=",paused);
            log_number("[AUDIO] sample before restart=",after);
            log_text("[AUDIO] FAIL paused position or restart\r\n");
            exit_code=5;
        } else {
            log_number("[AUDIO] paused sample=",paused);
            log_text("[AUDIO] PASS paused position and restart\r\n");
        }
    }
#endif
    for(wait=0;!exit_code && wait<500 && !(header.dwFlags&WHDR_DONE);++wait)Sleep(10);
    if(!(header.dwFlags&WHDR_DONE)) {
        waveOutReset(output);
        if(!exit_code) {
            log_text("[AUDIO] FAIL playback timeout\r\n");
            exit_code=3;
        }
    }
    result=waveOutUnprepareHeader(output,&header,sizeof(header));
    if(waveOutClose(output) || result) {
        log_text("[AUDIO] FAIL release output\r\n");
        if(!exit_code)exit_code=6;
    }
    if(module)FreeLibrary(module);
    if(!exit_code)log_text("[AUDIO] PASS playback completion\r\n");
    ExitProcess(exit_code);
}

/* Freestanding BlesKernOS Linux-ABI playback of the Wine quality WAV. */
typedef unsigned int u32;

static int syscall3(int number, int a, int b, int c) {
    int result;
    __asm__ volatile("int $0x80" : "=a"(result)
                     : "a"(number), "b"(a), "c"(b), "d"(c) : "memory");
    return result;
}

static void log_text(const char *text) {
    int length = 0;
    while (text[length]) ++length;
    syscall3(4, 1, (int)text, length);
}

static void delay(void) {
    const int interval[2] = {0, 2000000};
    syscall3(162, (int)interval, 0, 0);
}

static int play(void) {
    unsigned char header[44], data[4096];
    int input = syscall3(5, (int)"/SYSTEM/TEST/QUALITY.WAV", 0, 0);
    int dsp = syscall3(5, (int)"/dev/dsp", 04001, 0);
    if (input < 0 || dsp < 0 || syscall3(3, input, (int)header, sizeof(header)) != sizeof(header))
        return 1;
    int channels = header[22], hz = header[24] | (header[25] << 8), format = header[34];
    u32 size = header[40] | ((u32)header[41] << 8) |
               ((u32)header[42] << 16) | ((u32)header[43] << 24);
    if ((channels != 1 && channels != 2) || (format != 8 && format != 16) || !size ||
        syscall3(54, dsp, 0xc0045002, (int)&hz) < 0 ||
        syscall3(54, dsp, 0xc0045005, (int)&format) < 0 ||
        syscall3(54, dsp, 0xc0045006, (int)&channels) < 0)
        return 2;
    log_text("[AUDIO] QUALITY start\n");
    for (unsigned repeat = 0; repeat < 16; ++repeat) {
        if (syscall3(19, input, sizeof(header), 0) != sizeof(header)) return 3;
        for (u32 left = size; left;) {
            int requested = left < sizeof(data) ? left : sizeof(data);
            if (syscall3(3, input, (int)data, requested) != requested) return 4;
            for (int offset = 0, retries = 0; offset < requested;) {
                int count = syscall3(4, dsp, (int)&data[offset], requested - offset);
                if (count == -11 && ++retries < 1000) {
                    delay();
                    continue;
                }
                if (count <= 0) return 5;
                offset += count;
            }
            left -= requested;
        }
    }
    for (int retries = 0; retries < 200; ++retries) {
        int pending;
        if (syscall3(54, dsp, 0x80045017, (int)&pending) < 0) {
            /* Older bridge exposes the same queued bytes through GETOSPACE. */
            u32 space[4];
            if (syscall3(54, dsp, 0x8010500c, (int)space) < 0) return 6;
            pending = space[3] < space[1] * space[2];
        }
        if (!pending) {
            syscall3(6, dsp, 0, 0);
            syscall3(6, input, 0, 0);
            return 0;
        }
        delay();
    }
    return 7;
}

void _start(void) {
    int status = play();
    log_text(status ? "[AUDIO] FAIL native OSS playback\n" :
                      "[AUDIO] QUALITY PASS playback completed\n");
    syscall3(1, status, 0, 0);
    for (;;) {}
}

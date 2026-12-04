/* Freestanding i386 workload for the same Linux ABI used by Wine. */
#define PAGE 4096U
#define PAGES 256U
#define SIZE (PAGES * PAGE)
#define PASSES 4U
#define FILE_PATH "/SYSTEM/TEST/VMIO.DAT"

static int call3(int n, int a, int b, int c) {
    int result;
    __asm__ volatile("int $0x80" : "=a"(result) : "a"(n), "b"(a), "c"(b), "d"(c) : "memory");
    return result;
}

static char line[120];
static unsigned used;
static void text(const char *s) { while (*s) line[used++] = *s++; }
static void number(unsigned value) {
    char digits[10];
    unsigned count = 0;
    do {
        digits[count++] = '0' + value % 10U;
        value /= 10U;
    } while (value);
    while (count) line[used++] = digits[--count];
}
static void emit(void) {
    call3(4, 1, (int)line, used);
    used = 0;
}
static void quit(unsigned status) {
    call3(1, status, 0, 0);
    for (;;) {}
}
static void require(int condition, unsigned step) {
    if (condition) return;
    text("[VMPERF] FAIL step=");
    number(step);
    text("\n");
    emit();
    quit(step);
}
static unsigned time_ms(void) {
    struct { unsigned seconds, ns; } ts;
    require(call3(265, 1, (int)&ts, 0) == 0, 1);
    return ts.seconds * 1000U + ts.ns / 1000000U;
}
static void report(const char *phase, unsigned start, unsigned operations) {
    unsigned elapsed = time_ms() - start;
    text("[VMPERF] phase=");
    text(phase);
    text(" elapsed_ms=");
    number(elapsed);
    text(" operations=");
    number(operations);
    text("\n");
    emit();
}
static volatile unsigned char *map(int fd) {
    unsigned args[6] = {0, SIZE, fd < 0 ? 3U : 1U, fd < 0 ? 0x22U : 2U, fd, 0};
    unsigned addr = call3(90, (int)args, 0, 0);
    require(addr < 0xfffff000U, 2);
    return (volatile unsigned char *)addr;
}
void _start(void) {
    int fd = call3(5, (int)FILE_PATH, 0, 0);
    require(fd >= 0, 3);
    for (unsigned pass = 0; pass < PASSES; pass++) {
        unsigned start = time_ms();
        volatile unsigned char *file = map(fd);
        report("map-file", start, 1);
        start = time_ms();
        for (unsigned i = 0; i < PAGES; i++) {
            unsigned page = i * 73U % PAGES;
            require(file[page * PAGE] == (unsigned char)page, 4);
        }
        report("touch-file", start, PAGES);
        require(call3(91, (int)file, SIZE, 0) == 0, 5);
    }
    require(call3(6, fd, 0, 0) == 0, 6);
    volatile unsigned char *anon = map(-1);
    unsigned start = time_ms();
    for (unsigned i = 0; i < PAGES; i++) {
        require(anon[i * PAGE] == 0, 7);
        anon[i * PAGE] = (unsigned char)i;
    }
    report("touch-anon", start, PAGES);
    start = time_ms();
    for (unsigned i = 0; i < 32; i++) {
        int child = call3(120, 17, 0, 0); /* clone(SIGCHLD), fork semantics */
        require(child >= 0, 8);
        if (!child) {
            if (anon[0] != 0 || anon[(PAGES-1U)*PAGE] != PAGES-1U) quit(9);
            anon[0] = 1;
            quit(0);
        }
        int status = -1;
        require(call3(7, child, (int)&status, 0) == child && status == 0 && anon[0] == 0, 10);
    }
    report("fork-wait", start, 32);
    require(call3(91, (int)anon, SIZE, 0) == 0, 11);
    text("[VMPERF] DONE PASS\n");
    emit();
    quit(0);
}

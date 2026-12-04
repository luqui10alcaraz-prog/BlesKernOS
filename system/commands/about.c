#include "../../sdk/include/bleskernos_version.h"
#include "common.h"

static int run(int argc UNUSED, char **argv UNUSED) {
#if defined(BLES_ARCH_ARM32_RPI3)
    kprintf("BlesKernOS " BLESKERNOS_VERSION " ARM32 (C) Bles.INC 2026\n");
#else
    kprintf("BlesKernOS " BLESKERNOS_VERSION " (C) Bles.INC 2026\n");
#endif
    return 0;
}

BK_COMMAND_MAIN(run)

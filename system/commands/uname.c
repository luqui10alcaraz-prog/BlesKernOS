#include "../../sdk/include/bleskernos_version.h"
#include "common.h"

static int run(int argc UNUSED, char **argv UNUSED) {
#if defined(BLES_ARCH_ARM32_RPI3)
    kprintf("BlesKernOS " BLESKERNOS_VERSION " armv7-a API-%u\n", bk_sys_api_version());
#else
    kprintf("BlesKernOS " BLESKERNOS_VERSION " i386 API-%u\n", bk_sys_api_version());
#endif
    return 0;
}

BK_COMMAND_MAIN(run)

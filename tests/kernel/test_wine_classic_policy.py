#!/usr/bin/env python3
"""Compile the current RAM gate and guard against implicit Wine boot warmup."""
from pathlib import Path
import subprocess
import tempfile

root = Path(__file__).resolve().parents[2]
source = (root / 'kernel/core/kernel.c').read_text()
policy = (root / 'kernel/include/wine_policy.h').read_text()
policy = policy[policy.index('static inline bool'):]
policy = policy[:policy.index('\n}') + 2]
loader = (root / 'kernel/exec/elf_loader.c').read_text()
compat = (root / 'kernel/core/compat_mode.c').read_text()
compat = compat[compat.index('static uint32_t compat_task_limit_for_top'):]
compat = compat[:compat.index('\n}') + 2]
gate = loader[loader.index('    /* Apply the same RAM rule'):]
gate = gate[:gate.index('    kmemset(linux_modules')]
boot = source[source.index('void kernel_main(void)'):]
assert 'kernel_prepare_wine(' not in boot
assert '"--warmup"' not in boot
assert boot.index('[WINE:BOOT] deferred') < boot.index('[BKBOOT] DESKTOP RELEASED')
admin = (root / 'kernel/core/admin.c').read_text()
init = admin[admin.index('void admin_init(void)'):admin.index('bool admin_enabled(')]
assert 'entries[2].enabled = false;' in init and 'launched[2] = true;' in init

code = r'''
#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <strings.h>
static uint32_t physical_ram;
static uint32_t mm_total_bytes(void){return physical_ram;}
#define BK_MIB(n) ((n)*1024U*1024U)
#define TASK_MAX 128U
''' + policy + compat + r'''
static const char *g_elf_error;
static int launch_gate(const char *path){
''' + gate + r'''
 return 0;
}
int main(void){
 assert(compat_task_limit_for_top(64U<<20)==(BLESK_WINE_LOW_RAM_EXPERIMENT?TASK_MAX:32U));
 assert(compat_task_limit_for_top((56U<<20)-4096)==32U);
 assert(compat_task_limit_for_top(56U<<20)==(BLESK_WINE_LOW_RAM_EXPERIMENT?TASK_MAX:32U));
 assert(compat_task_limit_for_top(72U<<20)==32U);
 assert(compat_task_limit_for_top((128U<<20)-4096)==(BLESK_WINE_LOW_RAM_EXPERIMENT?TASK_MAX:32U));
 assert(compat_task_limit_for_top(128U<<20)==TASK_MAX);
 const uint32_t sizes[]={16U<<20,24U<<20,32U<<20,48U<<20,64U<<20,
     (128U<<20)-1,128U<<20,(128U<<20)+1,129U<<20,256U<<20};
 const char *launchers[]={"/WINEGATE/bin/wine-launch.ELF",
     "/winegate/BIN/WINE-LAUNCH","/WINEGATE/bin/wine-tool.ELF",
     "/WINEGATE/bin/wine-tool","/OPT/WINE/bin/wine",
     "/OPT/WINE/bin/wine-preloader","/OPT/WINE/bin/wineserver"};
 for(unsigned i=0;i<sizeof(sizes)/sizeof(sizes[0]);i++){
  physical_ram=sizes[i];
  bool enabled=BLESK_WINE_LOW_RAM_EXPERIMENT || physical_ram>(128U<<20);
  assert(wine_memory_allowed()==enabled);
  for(unsigned j=0;j<sizeof(launchers)/sizeof(launchers[0]);j++){
   g_elf_error=NULL;
   assert(launch_gate(launchers[j])==(enabled?0:-1));
   assert(enabled || g_elf_error);
  }
  assert(launch_gate("/SYSTEM/SERVICES/VISION.BEX")==0);
 }
 printf("PASS Wine policy experimental=%d: on-demand boot and launcher guards\n", BLESK_WINE_LOW_RAM_EXPERIMENT);
}
'''
with tempfile.TemporaryDirectory(prefix='bk-wine-policy-') as folder:
    path = Path(folder)
    (path / 'test.c').write_text(code)
    for experimental in (0, 1):
        subprocess.run(['gcc', '-O2', '-Wall', '-Wextra', '-Werror',
                        f'-DBLESK_WINE_LOW_RAM_EXPERIMENT={experimental}',
                        str(path/'test.c'), '-o', str(path/'test')], check=True)
        subprocess.run([str(path/'test')], check=True)

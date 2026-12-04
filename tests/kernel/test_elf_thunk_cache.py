#!/usr/bin/env python3
"""Run production thunk publication with allocator, lock and race instrumentation."""
from pathlib import Path
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[2]
source = (ROOT / 'kernel/exec/elf_loader.c').read_text()


def function(signature):
    begin = source.index(signature)
    return source[begin:source.index('\n}', begin) + 2] + '\n'


code = r'''
#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#define ELF_USER_THUNK_MAX 8U
#define ELF_USER_THUNK_SIZE 48U
#define ELF_USER_API_LABEL_MAX 32U
#define SYS_API_CALL 77U
#define GDT_USER_DATA 0x23U
#define kstrcmp strcmp
#define kstrncpy strncpy
#define kmemset memset
static uint8_t *g_user_thunks[ELF_USER_THUNK_MAX];
static uint32_t g_user_targets[ELF_USER_THUNK_MAX],g_user_api_domains[ELF_USER_THUNK_MAX];
static char g_user_api_labels[ELF_USER_THUNK_MAX][ELF_USER_API_LABEL_MAX];
static uint32_t g_user_thunk_count;
static uint32_t *g_user_errno_slot,*g_user_stdout_slot,*g_user_stderr_slot;
static unsigned g_user_thunk_lock,locked,allocations,frees;
static bool out_of_memory;
static unsigned race;
static uint32_t race_target;
static uint32_t kspin_lock_irqsave(unsigned *lock){assert(lock==&g_user_thunk_lock&&!locked);locked=1;return 0x200;}
static void kspin_unlock_irqrestore(unsigned *lock,uint32_t flags){assert(lock==&g_user_thunk_lock&&locked&&flags==0x200);locked=0;}
static uint32_t kernel_domain_mask_for_api(const char *name){return name[0]=='a'?1:name[0]=='b'?2:4;}
uint32_t elf_user_api_thunk(const char *,uint32_t);
static uint32_t elf_user_shared_data(const char *,uint32_t);
static void *kmalloc(unsigned size){
 assert(!locked);allocations++;
 if(out_of_memory)return NULL;
 unsigned hook=race;race=0;
 if(hook==1)assert(elf_user_api_thunk("alias-race",race_target));
 else if(hook==2)assert(elf_user_shared_data("stdout",race_target));
 return malloc(size);
}
static void kfree(void *p){assert(!locked);if(p){frees++;free(p);}}
static bool mm_set_allocation_owner(void *p,unsigned owner){assert(p&&!owner&&!locked);return true;}
'''
for signature in ['static bool elf_symbol_is_shared_data(', 'static uint32_t elf_user_shared_data(',
                  'static void elf_user_api_set_metadata(', 'uint32_t elf_user_api_thunk(']:
    code += function(signature)
code += r'''
int main(void) {
 char *name=malloc(80);strcpy(name,"alias-first");
 uint32_t first=elf_user_api_thunk(name,0x123400);assert(first&&allocations==1&&!frees);
 memset(name,'X',79);free(name);assert(!strcmp(g_user_api_labels[0],"alias-first"));
 out_of_memory=true;
 for(unsigned n=0;n<1000;n++)assert(elf_user_api_thunk("beta-alias",0x123400)==first);
 assert(allocations==1&&!frees&&g_user_api_domains[0]==3&&g_user_thunk_count==1);
 assert(!elf_user_api_thunk("new",0x678900));assert(g_user_thunk_count==1);
 out_of_memory=false;
 assert(((uint8_t *)(uintptr_t)first)[0]==0xb8&&((uint8_t *)(uintptr_t)first)[10]==0xcd);
 assert(((uint8_t *)(uintptr_t)first)[11]==0x80&&((uint8_t *)(uintptr_t)first)[26]==0xc3);
 unsigned before=allocations;
 race=1;race_target=0x774400;
 uint32_t second=elf_user_api_thunk("beta-race",race_target);
 assert(second&&g_user_thunk_count==2&&allocations==before+2&&frees==1&&g_user_api_domains[1]==3);
 uint32_t value=0xabcdef01;
 before=allocations;uint32_t shared=elf_user_api_thunk("errno",(uintptr_t)&value);
 assert(shared&&*(uint32_t *)(uintptr_t)shared==value&&allocations==before+1);
 out_of_memory=true;before=allocations;
 for(unsigned n=0;n<1000;n++)assert(elf_user_api_thunk("errno",(uintptr_t)&value)==shared);
 assert(allocations==before);out_of_memory=false;
 before=allocations;unsigned before_free=frees;race=2;race_target=(uintptr_t)&value;
 assert(elf_user_shared_data("stdout",race_target)&&allocations==before+2&&frees==before_free+1);
 for(unsigned n=2;n<ELF_USER_THUNK_MAX;n++)assert(elf_user_api_thunk("fill",0x900000+n*16));
 assert(g_user_thunk_count==ELF_USER_THUNK_MAX);
 before=allocations;before_free=frees;
 assert(!elf_user_api_thunk("overflow",0xeeeeeeee)&&allocations==before+1&&frees==before_free+1);
 out_of_memory=true;before=allocations;assert(elf_user_api_thunk("alias-last",0x123400)==first&&allocations==before);
 assert(!locked);
 for(unsigned n=0;n<g_user_thunk_count;n++)free(g_user_thunks[n]);
 free(g_user_errno_slot);free(g_user_stdout_slot);free(g_user_stderr_slot);
 puts("PASS: 2000 thunk/shared-data cache hits allocate nothing; OOM reuse, metadata lifetime/union, publication race and full-cache cleanup");
}
'''
with tempfile.TemporaryDirectory(prefix='bk-thunk-cache-') as temporary:
    directory = Path(temporary)
    (directory / 'test.c').write_text(code)
    subprocess.run(['gcc', '-m32', '-O2', '-Wall', '-Wextra', '-Werror', '-fno-pie', '-no-pie',
                    str(directory / 'test.c'), '-o', str(directory / 'test')], check=True)
    subprocess.run([str(directory / 'test')], check=True)

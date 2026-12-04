#!/usr/bin/env python3
"""Exercise supervisor frame reuse and the low-pool fallback for Linux signals."""

from pathlib import Path
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[2]
source = (ROOT / 'kernel/linux/i386_signal.inc').read_text()
start = source.index('typedef struct { uint32_t handler')
stop = source.index('#define LINUX_UNBLOCKABLE')

code = r'''
#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define TASK_CWD_LEN 260
#define PAGING_PAGE_SIZE 4096U
#define KSPINLOCK_INITIALIZER 0
#define kmemset memset
typedef int kspinlock_t;
typedef int registers_t;
static uint32_t kspin_lock_irqsave(kspinlock_t *lock) {
    assert(!*lock); *lock=1; return 0;
}
static void kspin_unlock_irqrestore(kspinlock_t *lock,uint32_t irq) {
    assert(*lock && !irq); *lock=0;
}

static _Alignas(4096) unsigned char frames[2][4096];
static bool used[2];
static unsigned guarded;
static bool deny_guarded;
static unsigned mm_vm_frame_free_pages(void) {return 18U-used[0]-used[1];}
static bool mm_vm_frame_alloc(uint32_t pages,uint32_t *out) {
    assert(pages==1);
    for(unsigned i=0;i<2;i++) {
        if(used[i])continue;
        memset(frames[i],0,4096);used[i]=true;
        *out=(uint32_t)(uintptr_t)frames[i];return true;
    }
    return false;
}
static void mm_vm_frame_free(uint32_t physical,uint32_t pages) {
    unsigned i=(physical-(uint32_t)(uintptr_t)frames)/4096;
    assert(pages==1 && i<2 && used[i]);used[i]=false;
}
static void *mm_alloc_guarded_stack(uint32_t requested,bool user,void **allocation,uint32_t *size) {
    assert(!user);
    if(deny_guarded)return NULL;
    *allocation=calloc(1,requested);assert(*allocation);
    *size=requested;guarded++;
    return *allocation;
}
static void mm_free_guarded_stack(void *allocation,void *ptr,uint32_t size) {
    assert(ptr==allocation && size && guarded);guarded--;free(allocation);
}
''' + source[start:stop] + r'''
int main(void) {
    void *allocations[5],*pointers[5];
    uint32_t sizes[5];
    for(unsigned i=0;i<5;i++) {
        uint32_t requested=i%2 ? sizeof(linux_actions) : sizeof(linux_signals);
        pointers[i]=linux_signal_alloc(requested,&allocations[i],&sizes[i]);
        assert(pointers[i]);
        if(i<4)assert(!allocations[i] && sizes[i]==0);
        memset(pointers[i],0x55,requested);
    }
    assert(allocations[4] && guarded==1 && mm_vm_frame_free_pages()==16);
    deny_guarded=true;
    void *allocation;
    uint32_t size;
    assert(!linux_signal_alloc(sizeof(linux_signals),&allocation,&size));
    linux_signal_free(pointers[1],allocations[1],sizes[1]);
    void *reused=linux_signal_alloc(sizeof(linux_actions),&allocation,&size);
    assert(reused==pointers[1] && !allocation && size==0);
    for(unsigned n=0;n<sizeof(linux_actions);n++)
        assert(!((unsigned char *)reused)[n]);
    for(unsigned i=0;i<5;i++)linux_signal_free(pointers[i],allocations[i],sizes[i]);
    assert(!g_linux_signal_slabs && !guarded && mm_vm_frame_free_pages()==18);
    puts("PASS Linux signal slab: mixed allocations, reserve fallback, zeroing, reuse and release");
}
'''

with tempfile.TemporaryDirectory(prefix='bk-signal-alloc-') as directory:
    source_file = Path(directory) / 'test.c'
    binary = Path(directory) / 'test'
    source_file.write_text(code)
    subprocess.run(['gcc', '-m32', '-O2', '-Wall', '-Wextra', '-Werror',
                    str(source_file), '-o', str(binary)], check=True)
    subprocess.run([str(binary)], check=True)

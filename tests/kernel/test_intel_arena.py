#!/usr/bin/env python3
"""Exercise production Gen2 GGTT map/unmap with fake MMIO and heap; no hardware."""
from pathlib import Path
import subprocess,tempfile
root=Path(__file__).resolve().parents[2]
s=(root/'kernel/drivers/graphics/intel_gma9xx_dvr.c').read_text()
defines='\n'.join(line for line in s.splitlines() if line.startswith(('#define GMA_','#define ALIGN_UP(')) and not line.startswith('#define GMA_LOCKED'))
code=r'''
#include <stdint.h>
#include <stddef.h>
#include <stdbool.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#include <assert.h>
typedef struct {size_t total_bytes,used_bytes,free_bytes,reserved_bytes;} system_memory_info_t;
enum {MM_SUBSYSTEM_DRIVER=7};
static uint32_t regs[0x80000/4],original[64U*1024U*1024U/4096U];
static struct {uint8_t *mmio;uint32_t aperture_base,aperture_size,mmio_size,fb_offset,owned_offset,owned_bytes;
 void *owned_raw;uint32_t *saved_ptes;struct {uint32_t pitch,height;} mode;} g_gma;
static system_memory_info_t ram;
static unsigned live,writes,flushes,alloc_calls,maps;
static bool idle=true,owner_ok=true,mmio_ok=true;
static size_t allocation_limit;
static void *kmalloc(size_t n){alloc_calls++;if(n>allocation_limit)return NULL;void *p=malloc(n);if(p)live++;return p;}
static void kfree(void *p){assert(p && live);live--;free(p);}
static bool mm_set_allocation_owner(void *p,uint32_t n){assert(p && !n);return owner_ok;}
static bool mm_set_allocation_subsystem(void *p,uint32_t n){assert(p && n==MM_SUBSYSTEM_DRIVER);return true;}
static void mm_get_system_info(system_memory_info_t *m){*m=ram;}
static uint32_t gma_read(uint32_t reg){assert(reg<sizeof regs);return regs[reg/4];}
static void gma_write(uint32_t reg,uint32_t val){assert(reg==0x2020U);regs[reg/4]=val;writes++;}
static bool gma_wait_idle(void){return idle;}
static bool paging_kernel_mmio_uncached(uint32_t address,uint32_t size){assert(address>=g_gma.aperture_base && size && size<=4U*1024U*1024U);maps++;return mmio_ok;}
static void host_flush(void){flushes++;}
#define kprintf printf
'''+defines+'\n'
for sig in ('static uint32_t gma_arena_budget(', 'static bool gma_uncached_range(', 'static bool gma_map_owned(', 'static void gma_unmap_owned('):
    start=s.index(sig);end=s.index('\n}',start)+2
    part=s[start:end]
    if sig.startswith('static bool gma_map_owned'):
        assert part.count('__asm__ volatile("wbinvd":::"memory");')==1
        part=part.replace('__asm__ volatile("wbinvd":::"memory");','host_flush();')
    code+=part+'\n'
code+=r'''
#define MIB (1024U*1024U)
static uint32_t *ptes(void){return regs+0x10000U/4U;}
static void reset(void){
 assert(!live);memset(regs,0,sizeof regs);memset(&g_gma,0,sizeof g_gma);
 g_gma.mmio=(void *)regs;g_gma.aperture_base=0xe0000000U;g_gma.aperture_size=64U*MIB;
 g_gma.mmio_size=sizeof regs;g_gma.mode.pitch=4096;g_gma.mode.height=768;
 regs[0x2020/4]=1;regs[GMA_DSPA_CNTR/4]=GMA_DISPLAY_PLANE_ENABLED;
 regs[GMA_DSPA_STRIDE/4]=4096;regs[0x6001c/4]=767;
 ram=(system_memory_info_t){256U*MIB,0,128U*MIB,0};allocation_limit=32U*MIB;
 idle=owner_ok=mmio_ok=true;writes=flushes=alloc_calls=maps=0;
 for(unsigned i=0;i<sizeof original/4;i++)original[i]=ptes()[i]=(i<<12)|0x15U;
}
static void check_map(uint32_t size){
 assert(gma_map_owned());assert(g_gma.owned_bytes==size && live==2 && flushes==1 && writes==1);
 uint32_t first=(g_gma.aperture_size-size)/4096U;
 uint32_t phys=ALIGN_UP((uint32_t)(uintptr_t)g_gma.owned_raw,4096U);
 for(unsigned i=0;i<sizeof original/4;i++){
  assert(ptes()[i]==(i<first?original[i]:((phys+(i-first)*4096U)|1U)));
  if(i>=first)assert(g_gma.saved_ptes[i-first]==original[i]);
 }
 unsigned calls=alloc_calls;assert(gma_map_owned() && alloc_calls==calls);
 gma_unmap_owned();
 assert(!live && !g_gma.owned_bytes && !g_gma.owned_offset && !g_gma.saved_ptes && !g_gma.owned_raw && writes==2);
 assert(!memcmp(ptes(),original,sizeof original));
}
static void check_reject(void){assert(!gma_map_owned() && !live && !writes && !flushes && !memcmp(ptes(),original,sizeof original));}
int main(void){
 reset();check_map(INTEL_GMA_LARGE_ARENA?16U*MIB:8U*MIB);
 reset();ram.total_bytes=64U*MIB;ram.free_bytes=20U*MIB;check_map(4U*MIB);
 reset();allocation_limit=8U*MIB+4095U;check_map(8U*MIB);
 reset();allocation_limit=4U*MIB+4095U;check_map(4U*MIB);
 reset();ram.free_bytes=12U*MIB;check_reject();
 reset();idle=false;check_reject();
 reset();owner_ok=false;check_reject();
 reset();mmio_ok=false;check_reject();
 reset();regs[GMA_RING_CTL/4]=GMA_RING_VALID|0xf000U;regs[GMA_RING_START/4]=57U*MIB;check_map(4U*MIB);
 reset();regs[GMA_RING_CTL/4]=GMA_RING_VALID|0xf000U;regs[GMA_RING_START/4]=63U*MIB;check_reject();
 reset();regs[GMA_DSPB_CNTR/4]=GMA_DISPLAY_PLANE_ENABLED|GMA_DISPLAY_PIPE_B;
 regs[GMA_DSPB_BASE/4]=55U*MIB;regs[GMA_DSPB_STRIDE/4]=4096;regs[0x6101c/4]=1023;
 check_map(4U*MIB);
 puts("PASS adaptive GGTT mapping, fallback, firmware ring/planes, PTE restoration, allocation/ownership/MMIO failure; FAKE MMIO only");
}
'''
with tempfile.TemporaryDirectory(prefix='bk-intel-arena-') as tmp:
    src=Path(tmp)/'arena.c';src.write_text(code)
    for bits in ([],['-m32']):
        for large in (0,1):
            binary=Path(tmp)/'arena'
            subprocess.run(['gcc',*bits,'-O1','-g','-Wall','-Wextra','-Werror','-fsanitize=address,undefined','-fno-sanitize-recover=all','-no-pie',f'-DINTEL_GMA_LARGE_ARENA={large}',str(src),'-o',str(binary)],check=True)
            subprocess.run([str(binary)],check=True)

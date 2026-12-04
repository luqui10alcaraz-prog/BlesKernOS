#!/usr/bin/env python3
"""Actual DMA chunking, completion, flush policy and bounce-buffer integrity."""
from pathlib import Path
import subprocess,tempfile
root=Path(__file__).resolve().parents[2]
ata=(root/'kernel/drivers/storage/ata.c').read_text()
source=ata.split('static bool ata_dma_transfer(',1)[1].split('static void ata_try_dma(',1)[0]
budget=ata[ata.rindex('typedef struct {',0,ata.index('} ata_poll_budget_t;')):ata.index('static bool ata_wait_not_busy(')]
probe=ata[ata.index('static void ata_try_dma('):ata.index('static bool ata_read_block_once(')]
code=r'''#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#undef NULL
#include "kernel/include/block.h"
#include "kernel/include/pci.h"
#define ATA_SECONDARY_IO 0x170
#define ATA_TRANSPORT_ATA 0
#define ATA_REG_FEATURES 1
#define ATA_REG_SECCOUNT0 2
#define ATA_REG_LBA0 3
#define ATA_REG_LBA1 4
#define ATA_REG_LBA2 5
#define ATA_REG_COMMAND 7
#define ATA_CMD_WRITE_DMA 0xca
#define ATA_CMD_READ_DMA 0xc8
#define ATA_CMD_CACHE_FLUSH 0xe7
#define kmemcpy memcpy
typedef struct {
 uint16_t io,ctrl;bool dma;uint32_t sectors;
 uint8_t transport,slave;bool dma_capable,udma2,pio32;
} ata_device_t;
typedef struct {uint32_t allocation,buffer,prd[2];uint16_t base;} ata_dma_channel_t;
static ata_dma_channel_t g_ata_dma[2];
static unsigned flushes,commands,polls,complete_after,polls_per_tick;
static bool error,fail_flush,fail_mode;static uint8_t engine,mode_register;
#define kprintf(...) ((void)0)
static bool ata_select_lba28(ata_device_t *d,uint32_t l){(void)d;(void)l;return true;}
static void outb(uint16_t p,uint8_t v){if(p==0xc000)engine=v;if(p==0x1f2)mode_register=v;if(p==0x1f7){if(v==ATA_CMD_CACHE_FLUSH)flushes++;if(v==ATA_CMD_WRITE_DMA || v==ATA_CMD_READ_DMA)commands++;}}
static uint8_t inb(uint16_t p){(void)p;if(error)return 2;if(engine&1 && ++polls<complete_after)return 1;return 4;}
static void outl(uint16_t p,uint32_t v){assert(p==0xc004 && v==(uint32_t)g_ata_dma[0].prd);}
static void ata_delay_400ns(uint16_t p){(void)p;}
static bool ata_wait_command_complete(ata_device_t *d){(void)d;return !fail_mode && !(flushes && fail_flush);}
static uint32_t pit_get_ticks(void){return polls_per_tick?polls/polls_per_tick:0;}
static uint32_t pit_get_frequency_hz(void){return 100;}
static bool smp_scheduler_started(void){return false;}
static void task_yield(void){assert(!"unexpected polling");}
static ata_device_t g_ata_devices[1];
static uint32_t g_ata_device_count=1, pci_enables;
static pci_device_t controller={.vendor_id=0x8086,.device_id=0x24ca,.class_code=1,.subclass=1,
    .prog_if=0x8a,.bars={[4]=0xc001}};
static uint16_t clock_cfg=0xf00f, timing_cfg=0x3333;
static uint8_t enable_cfg=0x0a;
uint32_t pci_device_count(void){return 1;}
const pci_device_t *pci_device_at(uint32_t index){assert(index==0);return &controller;}
bool pci_enable_command(const pci_device_t *dev,uint16_t flags){assert(dev==&controller && flags==5);pci_enables++;return true;}
uint8_t pci_config_read8(uint8_t bus,uint8_t slot,uint8_t function,uint8_t offset){
 (void)bus;(void)slot;(void)function;assert(offset==0x48);return enable_cfg;
}
uint16_t pci_config_read16(uint8_t bus,uint8_t slot,uint8_t function,uint8_t offset){
 (void)bus;(void)slot;(void)function;assert(offset==0x4a || offset==0x54);return offset==0x4a?timing_cfg:clock_cfg;
}
void pci_config_write8(uint8_t bus,uint8_t slot,uint8_t function,uint8_t offset,uint8_t value){
 assert(pci_config_read8(bus,slot,function,offset)==enable_cfg);enable_cfg=value;
}
void pci_config_write16(uint8_t bus,uint8_t slot,uint8_t function,uint8_t offset,uint16_t value){
 (void)pci_config_read16(bus,slot,function,offset);if(offset==0x4a)timing_cfg=value;else clock_cfg=value;
}
static uint32_t mm_vm_frame_free_pages(void){return 256;}
static bool mm_vm_frame_alloc(uint32_t pages,uint32_t *address){(void)pages;(void)address;assert(0);return false;}
'''+budget+r'''
static bool ata_dma_transfer('''+source+r'''
'''+probe+r'''
int main(void){void *bounce;assert(!posix_memalign(&bounce,65536,65536));g_ata_dma[0].buffer=(uint32_t)bounce;g_ata_dma[0].base=0xc000;
 ata_device_t d={.io=0x1f0,.ctrl=0x3f6,.dma=true,.sectors=10000};unsigned char data[129*512];memset(data,0x5a,sizeof(data));
 assert(ata_dma_transfer(&d,16,129,data,true,true));assert(commands==2 && flushes==1 && engine==0 && !memcmp(bounce,data,512));
 flushes=commands=0;assert(ata_dma_transfer(&d,16,8,data,true,false));assert(commands==1 && !flushes && engine==0 && !memcmp(bounce,data,4096));
 memset(bounce,0xa5,4096);assert(ata_dma_transfer(&d,16,8,data,false,true));for(unsigned i=0;i<4096;i++)assert(data[i]==0xa5);assert(!flushes && engine==8);
 error=true;assert(!ata_dma_transfer(&d,16,8,data,true,false));assert(!flushes && engine==0);error=false;fail_flush=true;
 assert(!ata_dma_transfer(&d,16,8,data,true,true));assert(flushes==1 && engine==0);
 fail_flush=false;polls=0;complete_after=10000020U;polls_per_tick=1000000U;
 assert(ata_dma_transfer(&d,16,1,data,true,false) && polls>=complete_after && engine==0);
 polls=0;polls_per_tick=0;
 assert(!ata_dma_transfer(&d,16,1,data,true,false) && polls==10000000U && engine==0);
 polls=0;polls_per_tick=1;
 assert(!ata_dma_transfer(&d,16,1,data,true,false) && polls==500U && engine==0);
 assert(!ata_dma_transfer(&d,9999,8,data,true,false));
 g_ata_devices[0]=(ata_device_t){.io=0x1f0,.ctrl=0x3f6,.sectors=10000,.dma_capable=true,.udma2=true};
 controller.prog_if=0x8b;ata_try_dma();assert(!pci_enables && !g_ata_devices[0].dma);
 controller.prog_if=0x0a;ata_try_dma();assert(!pci_enables && !g_ata_devices[0].dma);
 controller.prog_if=0x8a;fail_mode=true;ata_try_dma();
#if BLESK_ICH4M_DMA
 assert(pci_enables==1 && !g_ata_devices[0].dma && enable_cfg==0x0a && timing_cfg==0x3333 && clock_cfg==0xf00f);
 fail_mode=false;ata_try_dma();
 assert(pci_enables==2 && g_ata_devices[0].dma && mode_register==0x42);
 assert(enable_cfg==0x0b && timing_cfg==0x3332 && clock_cfg==0xe00e);
#else
 assert(!pci_enables && !g_ata_devices[0].dma && enable_cfg==0x0a && timing_cfg==0x3333 && clock_cfg==0xf00f);
#endif
 free(bounce);
 puts("PASS DMA chunking/bounce integrity, polling deadlines, durable/volatile flush and ICH4-M UDMA2 selection/rollback");}
'''
with tempfile.TemporaryDirectory(prefix='bk-dma-') as directory:
 d=Path(directory);(d/'test.c').write_text(code)
 for ich4m in (0, 1):
  subprocess.run(['gcc','-m32','-O2','-Wall','-Werror',f'-DBLESK_ICH4M_DMA={ich4m}',
                  '-I'+str(root),str(d/'test.c'),'-o',str(d/'test')],check=True)
  subprocess.run([str(d/'test')],check=True)

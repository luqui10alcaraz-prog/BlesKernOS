#!/usr/bin/env python3
"""Exercise the production mprotect walk, including cross-PDE atomic validation."""
import argparse
from pathlib import Path
import subprocess
import tempfile

root=Path(__file__).resolve().parents[2]
p=argparse.ArgumentParser(description=__doc__)
p.add_argument("--source",type=Path,default=root/"kernel/mm/paging.c")
a=p.parse_args()
src=a.source.read_text()
def extract(signature):
    start=src.index(signature)
    return src[start:src.index("\n}",start)+2]+"\n"
code=r"""
#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <stddef.h>
#include <stdio.h>
#include <string.h>
#define PAGING_PAGE_SIZE 4096U
#define PAGE_FRAME_4K 0xfffff000U
#define PAGE_PAGED 0x100U
#define PAGE_PRESENT 1U
#define PAGE_WRITABLE 2U
#define PAGE_USER 4U
#define PAGE_USER_NONE 0x200U
#define PAGE_PRIVATE_PTE 0x400U
#define PAGE_COPY_ON_WRITE 0x800U
typedef struct {unsigned table_count; uint16_t pde_index[3]; uint32_t *table[3];} paging_process_space_t;
static uint32_t tables[3][1024],before[3][1024],expected[3][1024];
static paging_process_space_t space={3,{385,1023,384},{tables[0],tables[1],tables[2]}};
static int g_paging_lock;
static unsigned held,published,kicked,waited;
static uint32_t kspin_lock_irqsave(int *p){assert(p==&g_paging_lock&&!held);held=1;return 123;}
static void kspin_unlock_irqrestore(int *p,uint32_t f){assert(p==&g_paging_lock&&held&&f==123);held=0;}
static paging_process_space_t *paging_find_space(uint32_t pid){assert(held);return pid==1?&space:NULL;}
static uint32_t paging_publish_change(void){assert(held);return ++published;}
static uint32_t paging_kick_generation(uint32_t pid){assert(!held&&pid==1);++kicked;return 2;}
static bool paging_wait_generation(uint32_t g,uint32_t m,uint32_t pid){assert(!held&&g==published&&m==2&&pid==1);++waited;return true;}
"""+extract("static bool paging_range_bounds(")+extract("static bool paging_process_access_mode(")+r"""
static uint32_t state=5;
static uint32_t next(void){state=state*1664525U+1013904223U;return state;}
static void prepare(void){
 for(unsigned t=0;t<3;t++)for(unsigned i=0;i<1024;i++){
  uint32_t bits=next();
  tables[t][i]=(bits&0xfffff000U)|PAGE_PRIVATE_PTE|
      ((bits&1)?PAGE_PRESENT:PAGE_PAGED)|
      ((bits&2)?PAGE_USER:PAGE_USER_NONE)|
      ((bits&4)?PAGE_WRITABLE:0)|((bits&8)?PAGE_COPY_ON_WRITE:0)|(bits&0x60);
 }
}
static void trial(uint32_t pid,uint32_t addr,uint32_t length,bool access,bool write,bool cow){
 memcpy(before,tables,sizeof tables);memcpy(expected,tables,sizeof tables);
 uint32_t first=0,end=0;
 bool ok=pid==1&&length>0&&((uint64_t)addr+length+4095U)<=0xffffffffU;
 if(ok){first=addr&~4095U;end=(addr+length+4095U)&~4095U;ok=end>first;}
 for(uint64_t a=first;ok&&a<end;a+=4096){
  unsigned t=0;
  while(t<space.table_count&&space.pde_index[t]!=(a>>22))++t;
  if(t==space.table_count){ok=false;break;}
  unsigned index=(a>>12)&1023;
  uint32_t e=before[t][index];
  if(!(e&PAGE_PRIVATE_PTE)||!(e&(PAGE_PRESENT|PAGE_PAGED))||!(e&(PAGE_USER|PAGE_USER_NONE))){ok=false;break;}
  expected[t][index]=(e&~(PAGE_USER|PAGE_USER_NONE|PAGE_WRITABLE|PAGE_COPY_ON_WRITE))|
      PAGE_PRIVATE_PTE|(access?PAGE_USER:PAGE_USER_NONE)|(write?(cow?PAGE_COPY_ON_WRITE:PAGE_WRITABLE):0);
 }
 if(!ok)memcpy(expected,before,sizeof before);
 bool changed=memcmp(before,expected,sizeof before)!=0;
 unsigned old=published;
 assert(paging_process_access_mode(pid,addr,length,access,write,cow)==ok);
 assert(!memcmp(tables,expected,sizeof tables));
 assert(!held&&published==old+changed&&kicked==published&&waited==published);
}
int main(void){
 const uint32_t base=0x60000000U,boundary=base+0x400000U;
 prepare();trial(1,boundary-8192,16384,true,true,false);
 trial(1,boundary-8192,16384,true,true,false);
 trial(1,boundary-1,2,false,false,false);
 trial(1,base,0x800000,true,true,true);
 /* Reject an inherited kernel PTE in the second table before touching the first. */
 prepare();tables[0][0]=0x12345007U;trial(1,boundary-4096,8192,false,false,false);
 prepare();trial(1,boundary+0x400000-4096,8192,true,true,true);
 prepare();trial(1,0xffc00000,0x3ff000,true,true,true);
 trial(1,0xfffff000,4096,true,true,false);
 trial(1,base,0,true,true,false);trial(2,base,4096,true,true,false);
 for(unsigned i=0;i<500;i++){
  prepare();
  uint32_t start=base+(next()%0x800000),len=1+(next()%0x10000);
  if(i%3==0)tables[next()%2?0:2][next()%1024]&=~PAGE_PRIVATE_PTE;
  uint32_t flags=next();
  trial(1,start,len,flags&1,flags&2,flags&4);
 }
 puts("PASS range walk: 510 cases, cross-PDE, COW, PROT_NONE, no-op, inherited/missing PTE, overflow, validation before edits");
}
"""
with tempfile.TemporaryDirectory(prefix="bk-paging-walk-") as temp:
    d=Path(temp)
    (d/"test.c").write_text(code)
    subprocess.run(["gcc","-O2","-Wall","-Wextra","-Werror",str(d/"test.c"),"-o",str(d/"test")],check=True)
    subprocess.run([str(d/"test")],check=True)

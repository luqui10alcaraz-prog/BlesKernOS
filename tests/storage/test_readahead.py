#!/usr/bin/env python3
"""Exercise production BFS4 read-ahead, bounds, coherence and failure fallback."""
from pathlib import Path
import subprocess,tempfile
root=Path(__file__).resolve().parents[2]
base=(root/'tests/storage/bfs4_host.c').read_text().split('int main(')[0]
base=base.replace('"../../kernel/','"'+str(root/'kernel')+'/')
base=base.replace('void *kmalloc(size_t n) { return malloc(n); }','static bool fail_alloc;\nvoid *kmalloc(size_t n) { return fail_alloc?NULL:malloc(n); }')
base=base.replace('uint32_t mm_total_bytes(void) { return 512U * 1024U * 1024U; }','static uint32_t ram=512U*1024U*1024U;\nuint32_t mm_total_bytes(void) { return ram; }\nuint32_t mm_physical_top(void) { return ram; }')
code=base+'\n#include "'+str(root/'kernel/drivers/storage/bfs4.c')+'"\n'+r'''
static unsigned reads,max_count;
static bool fail_long,fail_all;
static bool counted_read(block_device_t *d,uint32_t lba,uint8_t count,void *data){
 reads++;if(count>max_count)max_count=count;
 if(fail_all || (fail_long && count>8))return false;
 return host_read(d,lba,count,data);
}
static void cold(void){memset(g_cache,0,g_cache_slots*sizeof(*g_cache));reads=max_count=0;}
int main(int argc,char **argv){
 if(argc!=2 || !(disk=fopen(argv[1],"r+b")))return 2;
 block_device_t dev={0};dev.sector_count=32*1024*1024/512;dev.sector_size=512;
 dev.read=counted_read;dev.write=host_write;
 fat_fs_t fs;fat_dir_entry_t e;uint32_t got;
 bfs4_cache_defer_boot();
 require(bfs4_format(&dev,"READAHEAD") && bfs4_mount(&fs,&dev,0),"format/mount");
 require(!g_cache && !g_cache_slots,"boot mount waits for cache policy");
 bfs4_cache_complete_boot(true);
 require(g_cache_slots==1024,"recovery starts with half cache");
 free(g_cache);g_cache=NULL;g_cache_slots=0;
 bfs4_cache_defer_boot();
 bfs4_cache_complete_boot(false);
 require(g_cache_slots==2048,"large heap cache budget");
 bfs4_volume_t cached={.device=&dev};
 unsigned char warmed[4096]={0x71},found[4096];
 uint32_t block=0;
 while(bfs4_cache_base(&cached,block)>=512)block++;
 uint32_t epoch=bfs4_cache_epoch();
 bfs4_cache_publish(&cached,block,warmed,epoch);
 require(bfs4_cache_reclaim(4096)==1024*sizeof(*g_cache) && g_cache_slots==1024,"pressure drops half");
 require(bfs4_cache_lookup(&cached,block,found) && !memcmp(warmed,found,4096),"low set survives");
 bfs4_cache_publish(&cached,block+1,warmed,epoch);
 require(!bfs4_cache_lookup(&cached,block+1,found),"old generation cannot publish");
 require(bfs4_cache_reclaim(4096)==512*sizeof(*g_cache) && g_cache_slots==512,"pressure reaches floor");
 require(!bfs4_cache_reclaim(4096),"preserves minimum cache");
 unsigned char *data=malloc(64*4096+17),page[4096+32];
 for(unsigned i=0;i<64*4096+17;i++)data[i]=(i/4096*37+i%251)&255;
 require(bfs4_write(&fs,"/pages",data,64*4096+17) && bfs4_resolve(&fs,"/pages",&e),"write fixture");
 cold();
 for(unsigned i=0;i<64;i++){
  memset(page,0xa5,sizeof page);
  require(bfs4_read(&fs,&e,i*4096,page+16,4096,&got) && got==4096 && !memcmp(page+16,data+i*4096,4096),"page bytes");
  for(unsigned j=0;j<16;j++)require(page[j]==0xa5 && page[4112+j]==0xa5,"caller bounds");
 }
 require(reads==4 && max_count==128,"64 demand pages need four disk commands");
 cold();ram=64U*1024U*1024U;
 require(bfs4_read(&fs,&e,0,page,4096,&got) && got==4096,"warm first block only");
 reads=max_count=0;
 unsigned char mixed[8192];
 require(bfs4_read(&fs,&e,0,mixed,sizeof mixed,&got) && got==sizeof mixed &&
         !memcmp(mixed,data,sizeof mixed),"mixed cached and cold blocks");
 require(reads==1 && max_count==8,"only the cold 4 KiB block reaches disk");
 ram=512U*1024U*1024U;
 /* Small sequential USB requests trigger speculation only on the next
    block boundary; arbitrary offsets remain single-block reads. */
 dev.type=BLOCK_DEVICE_USB;cold();g_partial_seq_volume=NULL;
 for(unsigned i=0;i<64;i++)
  require(bfs4_read(&fs,&e,i*1024,page,1024,&got) && got==1024 && !memcmp(page,data+i*1024,1024),"small sequential bytes");
 require(reads==2 && max_count==128,"small sequential USB coalesced");
 cold();g_partial_seq_volume=NULL;
 for(unsigned i=0;i<8;i++){
  unsigned offset=((i*7)%16)*4096+113;
  require(bfs4_read(&fs,&e,offset,page,1024,&got) && got==1024 && !memcmp(page,data+offset,1024),"small random bytes");
 }
 require(reads==8 && max_count==8,"random unaligned USB remains demand-only");
 cold();g_partial_seq_volume=NULL;fail_long=true;
 require(bfs4_read(&fs,&e,3072,page,1024,&got),"prepare partial fallback");
 require(bfs4_read(&fs,&e,4096,page,1024,&got) && got==1024 && !memcmp(page,data+4096,1024) && reads==3,"partial speculative error falls back");
 fail_long=false;free(g_read_ahead);g_read_ahead=NULL;cold();g_partial_seq_volume=NULL;fail_alloc=true;
 require(bfs4_read(&fs,&e,3072,page,1024,&got) && bfs4_read(&fs,&e,4096,page,1024,&got) && reads==2 && max_count==8,"partial allocation failure falls back");
 fail_alloc=false;cold();g_partial_seq_volume=NULL;ram=64U*1024U*1024U;
 require(bfs4_read(&fs,&e,3072,page,1024,&got) && bfs4_read(&fs,&e,4096,page,1024,&got) && reads==2 && max_count==8,"partial low RAM keeps demand path");
 ram=512U*1024U*1024U;dev.type=BLOCK_DEVICE_NONE;cold();
 memset(page,0xa5,sizeof page);
 require(bfs4_read(&fs,&e,64*4096,page+16,4096,&got) && got==17 && !memcmp(page+16,data+64*4096,17),"partial EOF");
 require(reads==1 && page[33]==0xa5,"no speculative partial final page exposed");
 cold();fail_long=true;
 require(bfs4_read(&fs,&e,0,page,4096,&got) && got==4096 && !memcmp(page,data,4096) && reads==2,"failed speculative read falls back");
 fail_long=false;cold();fail_all=true;
 require(!bfs4_read(&fs,&e,0,page,4096,&got),"requested read failure is reported");
 fail_all=false;reads=0;
 require(bfs4_read(&fs,&e,0,page,4096,&got) && reads==1,"failed data never cached");
 free(g_read_ahead);g_read_ahead=NULL;cold();fail_alloc=true;
 require(bfs4_read(&fs,&e,0,page,4096,&got) && got==4096 && max_count==8,"allocation failure fallback");
 fail_alloc=false;cold();ram=64U*1024U*1024U;
 require(bfs4_read(&fs,&e,0,page,4096,&got) && max_count==8,"low memory fallback");
 ram=512U*1024U*1024U;
 memset(data,0x63,64*4096+17);
 require(bfs4_write(&fs,"/pages",data,64*4096+17),"overwrite prefetched data");
 require(bfs4_read(&fs,&e,7*4096,page,4096,&got) && !memcmp(page,data+7*4096,4096),"overwrite invalidates prefetched blocks");
 require(bfs4_remove(&fs,"/pages") && bfs4_write(&fs,"/pages",data,4096) && bfs4_resolve(&fs,"/pages",&e),"unlink/recreate");
 cold();require(bfs4_read(&fs,&e,0,page,4096,&got) && got==4096 && max_count==8,"single block EOF");
 /* Interleave allocations so the read-ahead cannot cross into another file. */
 for(unsigned i=1;i<8;i++){
  char other[32];sprintf(other,"/other%u",i);
  require(bfs4_write(&fs,other,data,4096),"fragment separator");
  require(bfs4_append(&fs,"/pages",data,i*4096,(i+1)*4096),"fragmented append");
 }
 cold();
 for(unsigned i=0;i<8;i++)require(bfs4_read(&fs,&e,i*4096,page,4096,&got) && got==4096 && !memcmp(page,data,4096),"fragmented bytes");
 require(max_count==8,"no prefetch across discontiguous extents");
 fat_check_report_t report;require(bfs4_check(&fs,&report) && !report.errors,"filesystem integrity");
 require(bfs4_unmount(&fs) && bfs4_mount(&fs,&dev,0),"remount");
 ram=63U*1024U*1024U;
#if BLESK_WINE_LOW_RAM_EXPERIMENT
 cold();
 uint32_t old_epoch=bfs4_cache_epoch();
 require(bfs4_cache_reclaim(4U*1024U*1024U)==448U*sizeof(*g_cache) && g_cache_slots==64,"experimental low RAM floor");
 bfs4_cache_publish(&cached,0,warmed,old_epoch);
 require(!bfs4_cache_lookup(&cached,0,found),"stale publish rejected after low RAM shrink");
 require(bfs4_read(&fs,&e,0,page,4096,&got) && got==4096 && !memcmp(page,data,4096),"read intact after shrink");
 require(!bfs4_cache_reclaim(4096),"experimental minimum preserved");
#else
 require(!bfs4_cache_reclaim(4096) && g_cache_slots==512,"normal floor unchanged");
#endif
 free(data);free(g_read_ahead);fclose(disk);
 puts("PASS BFS4 read-ahead: 64 pages/4 commands, bounds/EOF, fragmented extents, overwrite/unlink, failed I/O/OOM/low RAM fallback and remount");
}
'''
with tempfile.TemporaryDirectory(prefix='bk-bfs4-readahead-') as folder:
 d=Path(folder);(d/'test.c').write_text(code)
 for experimental in (0,1):
  with (d/'disk.img').open('wb') as f:f.truncate(32*1024*1024)
  subprocess.run(['gcc','-m32','-O2','-Wall','-Wextra','-Wno-stringop-truncation',f'-DBLESK_WINE_LOW_RAM_EXPERIMENT={experimental}',str(d/'test.c'),'-o',str(d/'test')],check=True)
  subprocess.run([str(d/'test'),str(d/'disk.img')],check=True)

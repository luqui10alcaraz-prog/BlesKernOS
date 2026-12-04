#!/usr/bin/env python3
"""Measure BFS4 bitmap home-sector traffic and verify allocation rollback."""
import argparse
from pathlib import Path
import subprocess
import tempfile

root=Path(__file__).resolve().parents[2]
p=argparse.ArgumentParser(description=__doc__)
p.add_argument("--source",type=Path,default=root/"kernel/drivers/storage/bfs4.c")
p.add_argument("--expect-optimized",action="store_true")
a=p.parse_args()
base=(root/"tests/storage/bfs4_host.c").read_text().split("int main(")[0]
base=base.replace('"../../kernel/','"'+str(root/"kernel")+'/')
code=base+'\n#include "'+str(a.source.resolve())+'"\n'+r'''
static unsigned data_sectors,inode_sectors,read_sectors,written_sectors;
static uint32_t data_start,data_end,inode_start,inode_end;
static bool observe,fail_bitmap;
static unsigned overlap(uint32_t lba,uint8_t n,uint32_t first,uint32_t last){
 unsigned total=0;
 for(unsigned i=0;i<n;i++)if(lba+i>=first&&lba+i<last)++total;
 return total;
}
static bool counted_read(block_device_t *d,uint32_t lba,uint8_t n,void *p){
 if(observe)read_sectors+=n;
 return host_read(d,lba,n,p);
}
static bool counted_write(block_device_t *d,uint32_t lba,uint8_t n,const void *p){
 unsigned b=overlap(lba,n,data_start,data_end),i=overlap(lba,n,inode_start,inode_end);
 if(observe){data_sectors+=b;inode_sectors+=i;written_sectors+=n;}
 if(fail_bitmap&&b){fail_bitmap=false;return false;}
 return host_write(d,lba,n,p);
}
static void start(void){data_sectors=inode_sectors=read_sectors=written_sectors=0;observe=true;}
static void counts(const char *label,unsigned old_d,unsigned new_d,unsigned old_i,unsigned new_i){
 observe=false;
 printf("%s bitmap_data=%u bitmap_inode=%u total_read=%u total_write=%u\n",label,data_sectors,inode_sectors,read_sectors,written_sectors);
#ifdef EXPECT_OPTIMIZED
 require(data_sectors==new_d&&inode_sectors==new_i,"optimized bitmap sectors");
#else
 require(data_sectors==old_d&&inode_sectors==old_i,"control bitmap sectors");
#endif
}
static void verify(fat_fs_t *fs,const char *name,const void *data,uint32_t n){
 fat_dir_entry_t e;uint32_t got;unsigned char buf[8192];
 require(n<=sizeof buf&&bfs4_resolve(fs,name,&e)&&e.size==n&&
         bfs4_read(fs,&e,0,buf,n,&got)&&got==n&&!memcmp(buf,data,n),"file content");
}
int main(int argc,char **argv){
 if(argc!=2||!(disk=fopen(argv[1],"r+b")))return 2;
 block_device_t d={0};d.sector_count=160U*1024U*1024U/512U;d.sector_size=512;
 d.read=counted_read;d.write=counted_write;d.type=BLOCK_DEVICE_USB;
 fat_fs_t fs;fat_check_report_t report;unsigned char data[8192];uint32_t ino;
 for(unsigned i=0;i<sizeof data;i++)data[i]=(i*37U+i/251U)&255U;
 require(bfs4_format(&d,"BITMAP")&&bfs4_mount(&fs,&d,0),"format/mount");
 bfs4_volume_t *v=bfs4_volume(&fs);
 data_start=v->start_lba+v->super.block_bitmap_start*8U;
 data_end=data_start+v->super.block_bitmap_blocks*8U;
 inode_start=v->start_lba+v->super.inode_bitmap_start*8U;
 inode_end=inode_start+v->super.inode_bitmap_blocks*8U;
 require(bfs4_write(&fs,"/sentinel",data,17),"seed");
 start();require(bfs4_write(&fs,"/small",data,17),"small create");
 counts("small create",8,1,8,1);
 v->allocation_hint=4095U;
 start();require(bfs4_write(&fs,"/cross-sector",data,sizeof data),"cross sector create");
 counts("cross sector",8,2,8,1);
 require(bfs4_lookup(v,"/cross-sector",&ino)&&v->inodes[ino].extents[0].start==4095U,"exact extent");
 v->allocation_hint=32767U;
 start();require(bfs4_write(&fs,"/cross-block",data,sizeof data),"cross block create");
 counts("cross block",16,2,8,1);
 require(bfs4_lookup(v,"/cross-block",&ino)&&v->inodes[ino].extents[0].start==32767U,"exact extent");
 start();require(bfs4_remove(&fs,"/small"),"remove");
 counts("remove",8,8,8,1);
 uint32_t free_before=v->super.free_blocks;
 fail_bitmap=true;require(!bfs4_write(&fs,"/failed",data,17),"failed allocation reported");
 require(!fail_bitmap&&!bfs4_lookup(v,"/failed",&ino)&&v->super.free_blocks==free_before,"rollback");
 require(bfs4_check(&fs,&report)&&!report.errors,"integrity before remount");
 require(bfs4_unmount(&fs)&&bfs4_mount(&fs,&d,0),"remount");
 verify(&fs,"/sentinel",data,17);verify(&fs,"/cross-sector",data,sizeof data);verify(&fs,"/cross-block",data,sizeof data);
 require(bfs4_check(&fs,&report)&&!report.errors,"integrity after remount");
 fclose(disk);puts("PASS bitmap sector boundaries, removal, rollback and remount");
}
'''
with tempfile.TemporaryDirectory(prefix="bk-bitmap-sector-") as tmp:
 d=Path(tmp);(d/"test.c").write_text(code)
 with (d/"disk.img").open("wb") as f:f.truncate(160*1024*1024)
 cmd=["gcc","-m32","-O2","-I"+str(root/"kernel/drivers/storage")]
 if a.expect_optimized:cmd+=["-DEXPECT_OPTIMIZED"]
 subprocess.run(cmd+[str(d/"test.c"),"-o",str(d/"test")],check=True)
 subprocess.run([str(d/"test"),str(d/"disk.img")],check=True)

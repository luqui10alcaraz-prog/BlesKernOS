#!/usr/bin/env python3
"""Check BFS4 partial-sector writes, data traffic, and preserved surrounding bytes."""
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
base=base.replace('"../../kernel/','"'+str(root/"kernel")+"/")
code=base+'\n#include "'+str(a.source.resolve())+'"\n'+r'''
static uint32_t data_lba[2];
static unsigned rsectors,wsectors;
static bool fail_data_write;
static unsigned data_sectors(uint32_t lba,uint8_t count) {
    unsigned n=0;
    for(unsigned i=0;i<count;i++)for(unsigned j=0;j<2;j++)
        if(data_lba[j] && lba+i>=data_lba[j] && lba+i-data_lba[j]<8U)n++;
    return n;
}
static bool counted_read(block_device_t *d,uint32_t lba,uint8_t count,void *p){
    rsectors+=data_sectors(lba,count);return host_read(d,lba,count,p);
}
static bool counted_write(block_device_t *d,uint32_t lba,uint8_t count,const void *p){
    unsigned n=data_sectors(lba,count);wsectors+=n;
    if(n && fail_data_write){fail_data_write=false;return false;}
    return host_write(d,lba,count,p);
}
static void expected_io(const char *label,unsigned old_r,unsigned old_w,
                        unsigned new_r,unsigned new_w) {
    printf("%s: data_read_sectors=%u data_written_sectors=%u\n",label,rsectors,wsectors);
#ifdef EXPECT_OPTIMIZED
    require(rsectors==new_r && wsectors==new_w,"optimized data I/O counts");
#else
    require(rsectors==old_r && wsectors==old_w,"control data I/O counts");
#endif
}
static void verify(fat_fs_t *fs,unsigned char *expected,uint32_t size){
    fat_dir_entry_t e;uint32_t got;unsigned char actual[8192];
    require(bfs4_resolve(fs,"/file",&e) && e.size==size,"file size");
    require(bfs4_read(fs,&e,0,actual,size,&got) && got==size &&
            !memcmp(actual,expected,size),"all surrounding bytes intact");
}
int main(int argc,char **argv){
    if(argc!=2 || !(disk=fopen(argv[1],"r+b")))return 2;
    block_device_t d={0};d.sector_count=32*1024*1024/512;d.sector_size=512;
    d.read=counted_read;d.write=counted_write;d.type=BLOCK_DEVICE_USB;
    fat_fs_t fs;unsigned char expected[8192],input[512];uint32_t ino;
    for(unsigned i=0;i<sizeof(expected);i++)expected[i]=(i*37U+i/251U)&255;
    memset(input,0xE3,sizeof(input));
    require(bfs4_format(&d,"SECTORIO") && bfs4_mount(&fs,&d,0),"format/mount");
    require(bfs4_write(&fs,"/file",expected,sizeof(expected)),"seed");
    bfs4_volume_t *v=bfs4_volume(&fs);
    require(bfs4_lookup(v,"/file",&ino),"lookup");
    for(unsigned i=0;i<2;i++)data_lba[i]=v->start_lba+8U*bfs4_map(v,&v->inodes[ino],i);
    verify(&fs,expected,sizeof(expected)); /* warm the read cache */
    const unsigned cases[][6]={{700,1,8,8,1,1},{511,3,8,8,2,2},
                                {1024,512,8,8,0,1},{4095,2,16,16,2,2}};
    const char *labels[]={"one byte","sector crossing","aligned sector","block crossing"};
    for(unsigned i=0;i<4;i++){
        unsigned off=cases[i][0],len=cases[i][1];
        rsectors=wsectors=0;
        require(bfs4_write_at(&fs,"/file",off,input,len),"partial write");
        expected_io(labels[i],cases[i][2],cases[i][3],cases[i][4],cases[i][5]);
        memcpy(expected+off,input,len);verify(&fs,expected,sizeof(expected));
    }
    require(bfs4_resize(&fs,"/file",6000),"shrink inside allocated block");
    require(bfs4_write_at(&fs,"/file",7000,input,3),"extend with zero gap");
    memset(expected+6000,0,1000);memcpy(expected+7000,input,3);
    verify(&fs,expected,7003);
    require(bfs4_unmount(&fs) && bfs4_mount(&fs,&d,0),"remount");
    verify(&fs,expected,7003);
    fat_check_report_t report;require(bfs4_check(&fs,&report) && !report.errors,"integrity");
    fail_data_write=true;
    require(!bfs4_write_at(&fs,"/file",100,input,1),"failed write reported");
    require(!fail_data_write,"failure was reached");
    require(bfs4_check(&fs,&report) && !report.errors,"integrity after failure");
    verify(&fs,expected,7003);
    fclose(disk);
    puts("PASS partial sectors, alignment, cross-block, zero gap, cache coherence, remount and failed write");
}
'''
with tempfile.TemporaryDirectory(prefix="bk-sector-io-") as td:
    d=Path(td);(d/"test.c").write_text(code)
    with (d/"disk.img").open("wb") as f:f.truncate(32*1024*1024)
    cmd=["gcc","-m32","-O2","-I"+str(root/"kernel/drivers/storage")]
    if a.expect_optimized:cmd+=["-DEXPECT_OPTIMIZED"]
    subprocess.run(cmd+[str(d/"test.c"),"-o",str(d/"test")],check=True)
    subprocess.run([str(d/"test"),str(d/"disk.img")],check=True)

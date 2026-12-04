#!/usr/bin/env python3
"""Verify BFS4 first-batch publication ordering and legacy/wrap fallback."""
import argparse
import subprocess
import tempfile
from pathlib import Path

root=Path(__file__).resolve().parents[2]
p=argparse.ArgumentParser(description=__doc__)
p.add_argument("--journal",type=Path,default=root/"kernel/drivers/storage/bfs4_journal.inc")
p.add_argument("--expect-optimized",action="store_true")
a=p.parse_args()
base=(root/"tests/storage/bfs4_host.c").read_text().split("int main(")[0]
base=base.replace('"../../kernel/','"'+str(root/"kernel")+'/')
driver=root/"kernel/drivers/storage/bfs4.c"
code=r'''
static unsigned writes,headers,empty_active;
static uint32_t first_record_order,first_active_order,first_home_order;
static bool observe;
static bool counted_write(block_device_t *d,uint32_t lba,uint8_t count,const void *data){
    if(observe){
        ++writes;
        if(lba==BFS4_JOURNAL_LBA || lba==BFS4_JOURNAL_LBA+1U){
            const bfs4_journal_header_t *h=data;
            ++headers;
            if(h->active && !h->count)++empty_active;
            if(h->active && h->count && !first_active_order)first_active_order=writes;
        } else if(lba>=BFS4_JOURNAL_LBA+2U && lba<BFS4_JOURNAL_LBA+2U+2U*BFS4_JOURNAL_MAX){
            if(!first_record_order)first_record_order=writes;
        } else if(lba>=BFS4_BOOT_SECTORS && !first_home_order)first_home_order=writes;
    }
    return host_write(d,lba,count,data);
}
static void reset_observation(void){
    writes=headers=empty_active=0;
    first_record_order=first_active_order=first_home_order=0;
    observe=true;
}
static void check_order(unsigned expect_empty){
    observe=false;
    printf("writes=%u headers=%u empty_active=%u record=%u active=%u home=%u\n",
           writes,headers,empty_active,first_record_order,first_active_order,first_home_order);
    require(empty_active==expect_empty,"expected activation policy");
    require(first_record_order && first_record_order<first_active_order &&
            first_active_order<first_home_order,"durable undo before metadata overwrite");
}
int main(int argc,char **argv){
    if(argc!=2 || !(disk=fopen(argv[1],"r+b")))return 2;
    block_device_t d={0};d.sector_count=32*1024*1024/512;d.sector_size=512;
    d.read=host_read;d.write=counted_write;d.type=BLOCK_DEVICE_USB;
    fat_fs_t fs;fat_check_report_t report;
    require(bfs4_format(&d,"START") && bfs4_mount(&fs,&d,0),"format/mount");
    require(bfs4_write(&fs,"/file","unchanged",9),"seed");
    require(bfs4_volume(&fs)->journal_sequence!=0,"persisted header");
    reset_observation();
    require(bfs4_set_mode(&fs,"/file",0600),"chmod");
#ifdef EXPECT_OPTIMIZED
    check_order(0);
#else
    check_order(1);
#endif
    require(bfs4_sync(&fs) && bfs4_unmount(&fs),"checkpoint/unmount");
    /* Format-compatible legacy volume: both headers and records all zero. */
    unsigned char zero[512]={0};
    for(unsigned i=0;i<2+2*BFS4_JOURNAL_MAX;i++)
        require(host_write(&d,BFS4_JOURNAL_LBA+i,1,zero),"legacy zero log");
    require(bfs4_mount(&fs,&d,0),"legacy mount");
    require(!bfs4_volume(&fs)->journal_sequence,"legacy sequence");
    reset_observation();
    require(bfs4_set_mode(&fs,"/file",0644),"legacy first chmod");
    check_order(1);
    require(bfs4_sync(&fs) && bfs4_unmount(&fs),"legacy checkpoint");
    require(bfs4_mount(&fs,&d,0) && bfs4_check(&fs,&report) && !report.errors,"legacy remount integrity");
    /* Simulate a valid inactive sequence-zero header after wrap. */
    bfs4_journal_header_t h;
    require(bfs4_journal_header(&d,0,&h) && !h.active,"inactive header");
    h.sequence=0;h.crc=bfs4_crc(&h,508U);
    require(bfs4_unmount(&fs),"unmount before wrap");
    require(host_write(&d,BFS4_JOURNAL_LBA,1,&h) &&
            host_write(&d,BFS4_JOURNAL_LBA+1,1,zero),"install wrap header");
    require(bfs4_mount(&fs,&d,0) && !bfs4_volume(&fs)->journal_sequence,"wrap mount");
    reset_observation();
    require(bfs4_set_mode(&fs,"/file",0600),"wrap chmod");
    check_order(1);
    require(bfs4_sync(&fs) && bfs4_unmount(&fs) && bfs4_mount(&fs,&d,0),"wrap remount");
    require(bfs4_check(&fs,&report) && !report.errors,"wrap integrity");
    fat_dir_entry_t e;uint32_t n;char buf[9];
    require(bfs4_resolve(&fs,"/file",&e) && bfs4_read(&fs,&e,0,buf,sizeof(buf),&n) &&
            n==9 && !memcmp(buf,"unchanged",9),"unrelated data intact");
    fclose(disk);
    puts("PASS first batch ordering, legacy zero journal, sequence-zero fallback");
}
'''
with tempfile.TemporaryDirectory(prefix="bk-journal-start-") as tmp:
    d=Path(tmp)
    # Use identical BFS4 source except for the selected journal include.
    text=driver.read_text().replace('#include "bfs4_journal.inc"','#include "'+str(a.journal.resolve())+'"')
    # The original file uses sibling includes and ../ paths.
    (d/"driver.c").write_text(text)
    (d/"test.c").write_text(base+'\n#include "'+str(d/"driver.c")+'"\n'+code)
    with (d/"disk.img").open("wb") as f:f.truncate(32*1024*1024)
    cmd=["gcc","-m32","-O2","-I"+str(driver.parent)]
    if a.expect_optimized:cmd+=["-DEXPECT_OPTIMIZED"]
    subprocess.run(cmd+[str(d/"test.c"),"-o",str(d/"test")],check=True)
    subprocess.run([str(d/"test"),str(d/"disk.img")],check=True)

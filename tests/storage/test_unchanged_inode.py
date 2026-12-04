#!/usr/bin/env python3
"""Measure real BFS4 same-second overwrite I/O and verify remounted bytes."""
import argparse
import subprocess
import tempfile
from pathlib import Path

root = Path(__file__).resolve().parents[2]
p = argparse.ArgumentParser(description=__doc__)
p.add_argument('--source', type=Path, default=root/'kernel/drivers/storage/bfs4.c')
p.add_argument('--expect-optimized', action='store_true')
a = p.parse_args()
base = (root/'tests/storage/bfs4_host.c').read_text().split('int main(')[0]
base = base.replace('"../../kernel/', '"' + str(root/'kernel') + '/')
base = base.replace('uint32_t pit_get_uptime_seconds(void) { return 1; }',
                    'static uint32_t clock_seconds=1;\nuint32_t pit_get_uptime_seconds(void) { return clock_seconds; }')
code = base + '\n#include "' + str(a.source.resolve()) + '"\n' + r'''
static unsigned reads, writes, sectors;
static bool fail_data;
static bool counted_read(block_device_t *d,uint32_t lba,uint8_t count,void *data) {
    ++reads;return host_read(d,lba,count,data);
}
static bool counted_write(block_device_t *d,uint32_t lba,uint8_t count,const void *data) {
    ++writes;sectors+=count;
    if(fail_data){fail_data=false;return false;}
    return host_write(d,lba,count,data);
}
int main(int argc,char **argv) {
    if(argc!=2 || !(disk=fopen(argv[1],"r+b")))return 2;
    block_device_t dev={0};dev.sector_count=32*1024*1024/512;dev.sector_size=512;
    dev.read=counted_read;dev.write=counted_write;dev.type=BLOCK_DEVICE_USB;
    fat_fs_t fs;fat_dir_entry_t e;uint32_t got,access,modify;
    unsigned char data[4096],actual[4096];
    memset(data,0x41,sizeof(data));
    require(bfs4_format(&dev,"INODEIO") && bfs4_mount(&fs,&dev,0),"format/mount");
    bfs4_cache_complete_boot(false);
    require(bfs4_write(&fs,"/file",data,sizeof(data)),"initial file");
    require(bfs4_get_times(&fs,"/file",&access,&modify),"initial timestamp");
    reads=writes=sectors=0;
    for(unsigned i=0;i<32;i++){
        data[i]=(unsigned char)i;
        require(bfs4_write_at(&fs,"/file",i,&data[i],1),"same-second overwrite");
    }
    printf("same-second: reads=%u writes=%u written_sectors=%u\n",reads,writes,sectors);
#ifdef EXPECT_OPTIMIZED
    require(writes==32 && sectors==32*8,"only durable data writes remain");
#endif
    uint32_t old_modify=modify;
    clock_seconds++;
    reads=writes=sectors=0;
    data[32]=0x73;
    require(bfs4_write_at(&fs,"/file",32,&data[32],1),"timestamp-changing overwrite");
    require(bfs4_get_times(&fs,"/file",&access,&modify) && modify==old_modify+1,"mtime updated");
    require(writes>1,"changed metadata remains journaled");
    printf("timestamp change: reads=%u writes=%u written_sectors=%u\n",reads,writes,sectors);
    require(bfs4_sync(&fs),"clean checkpoint");
    data[33]=0x66;
    require(bfs4_write_at(&fs,"/file",33,&data[33],1),"first write after clean checkpoint");
    require(bfs4_volume(&fs)->super.state==BFS4_DIRTY,"data write marks dirty");
    require(bfs4_unmount(&fs) && bfs4_mount(&fs,&dev,0),"remount");
    require(bfs4_resolve(&fs,"/file",&e) && bfs4_read(&fs,&e,0,actual,sizeof(actual),&got)
            && got==sizeof(data) && !memcmp(actual,data,sizeof(data)),"remounted data");
    require(bfs4_get_times(&fs,"/file",&access,&modify) && modify==old_modify+1,"remounted mtime");
    require(bfs4_write_at(&fs,"/file",4096,"X",1),"grow file");
    require(bfs4_resolve(&fs,"/file",&e) && e.size==4097,"new EOF");
    require(bfs4_read(&fs,&e,4096,actual,1,&got) && got==1 && actual[0]=='X',"new byte");
    fat_check_report_t report;require(bfs4_check(&fs,&report) && !report.errors,"integrity");
    fail_data=true;
    require(!bfs4_write_at(&fs,"/file",0,"Y",1),"failed durable data write is reported");
    require(bfs4_check(&fs,&report) && !report.errors,"integrity after failure");
    fclose(disk);
    puts("PASS overwrite, timestamp, dirty checkpoint, remount, growth and failed write");
}
'''
with tempfile.TemporaryDirectory(prefix='bk-inode-io-') as folder:
    d=Path(folder);(d/'test.c').write_text(code)
    with (d/'disk.img').open('wb') as f: f.truncate(32*1024*1024)
    args=['gcc','-m32','-O2','-I'+str(root/'kernel/drivers/storage')]
    if a.expect_optimized: args+=['-DEXPECT_OPTIMIZED']
    subprocess.run(args+[str(d/'test.c'),'-o',str(d/'test')],check=True)
    subprocess.run([str(d/'test'),str(d/'disk.img')],check=True)

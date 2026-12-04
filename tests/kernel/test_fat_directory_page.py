#!/usr/bin/env python3
"""Exercise the real FAT page scanner with controlled sectors and clusters."""
from pathlib import Path
import subprocess,tempfile
root=Path(__file__).resolve().parents[2]
source=(root/'kernel/drivers/storage/fat.c').read_text(encoding='utf-8')
start=source.index('static bool list_directory_page(')
body=source[start:source.index('\n}',start)+2]
code=r'''
#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#define FAT_TYPE_FAT12 12
#define FAT_TYPE_FAT16 16
#define FAT_TYPE_FAT32 32
typedef struct {int type;uint32_t bytes_per_sector,sectors_per_cluster,first_fat_sector,num_fats,fat_size_sectors,root_dir_sectors,total_clusters;} fat_fs_t;
typedef struct {uint8_t value;} fat_dir_entry_t;
typedef struct {int unused;} fat_lfn_state_t;
static uint8_t contents[512];static bool fail;
static void fat_lfn_reset(fat_lfn_state_t *s){(void)s;}
static bool parse_dir_entry_lfn(const uint8_t *p,fat_lfn_state_t *s,fat_dir_entry_t *out){(void)s;if(!p[0] || p[0]==0xe5)return false;out->value=p[0];return true;}
static bool read_sector(const fat_fs_t *f,uint32_t sector,uint8_t *out){(void)f;(void)sector;if(fail)return false;memcpy(out,contents,512);return true;}
static bool read_cluster(const fat_fs_t *f,uint32_t cluster,uint8_t *out){(void)cluster;return read_sector(f,0,out);}
static uint32_t get_next_cluster(const fat_fs_t *f,uint32_t cluster){(void)f;(void)cluster;return 0xffffffffU;}
static void *kmalloc(size_t n){return malloc(n);}static void kfree(void *p){free(p);}
static void bootsplash_pulse(void){}static void task_yield(void){}
'''+body+r'''
int main(void){
 fat_fs_t fs={FAT_TYPE_FAT16,512,1,0,0,0,1,8};fat_dir_entry_t out[2];uint32_t count;bool more;
 for(unsigned i=0;i<5;i++)contents[i*32]=(uint8_t)('a'+i);
 assert(list_directory_page(&fs,0,0,out,2,&count,&more) && count==2 && more && out[0].value=='a' && out[1].value=='b');
 assert(list_directory_page(&fs,0,2,out,2,&count,&more) && count==2 && more && out[0].value=='c' && out[1].value=='d');
 assert(list_directory_page(&fs,0,4,out,2,&count,&more) && count==1 && !more && out[0].value=='e');
 assert(list_directory_page(&fs,0,50,out,2,&count,&more) && !count && !more);
 fs.type=FAT_TYPE_FAT32;assert(list_directory_page(&fs,2,1,out,2,&count,&more) && count==2 && more && out[0].value=='b');
 fail=true;assert(!list_directory_page(&fs,2,0,out,2,&count,&more));
 puts("FAT directory paging: PASS");
}
'''
with tempfile.TemporaryDirectory() as temp:
    path=Path(temp)/'test.c';path.write_text(code,encoding='utf-8');binary=path.with_suffix('')
    subprocess.run(['gcc','-std=c11','-Wall','-Wextra','-Werror','-fsanitize=address,undefined','-fno-pie','-no-pie',str(path),'-o',str(binary)],check=True)
    subprocess.run([str(binary)],check=True)

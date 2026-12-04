#!/usr/bin/env python3
"""Exercise real directory-cache growth and failure cleanup at low RAM."""
from pathlib import Path
import subprocess
import tempfile

root = Path(__file__).resolve().parents[2]
source = (root / 'kernel/drivers/core/vfs.c').read_text(encoding='utf-8')
body = source[source.index('static void vfs_drop_dir_cache('):source.index('static bool vfs_cache_reserve(')]
code = r'''
#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdlib.h>
#include <stdio.h>
#define FAT_MAX_DIR_ENTRIES 128U
#define VFS_LISTDIR_HARD_LIMIT 8192U
#define VFS_FILE_FAT 0
typedef struct { uint32_t id; bool is_directory; } fat_dir_entry_t;
typedef struct { uint32_t id; } fat_dir_metadata_t;
typedef struct { int unused; } fat_fs_t;
typedef struct { int source; struct { struct {fat_fs_t fs; fat_dir_entry_t entry;} fat; } entry;
 fat_dir_entry_t *dir_cache; fat_dir_metadata_t *dir_metadata; uint32_t dir_cache_count; bool dir_cache_loaded;
} vfs_file_t;
static uint32_t physical_top=64U<<20, item_count, first_capacity, calls, live, fail_call;
static __attribute__((unused)) uint32_t mm_physical_top(void){return physical_top;}
static void *kmalloc(size_t n){if(++calls==fail_call)return NULL;void *p=malloc(n);if(p)live++;return p;}
static void kfree(void *p){if(p){assert(live);live--;free(p);}}
static void *krealloc(void *p,size_t n){return realloc(p,n);}
static bool mm_set_allocation_owner(void *p,uint32_t owner){return p && owner==0;}
static bool fat_list_dir_metadata(const fat_fs_t *fs,const fat_dir_entry_t *dir,
 fat_dir_entry_t *entries,fat_dir_metadata_t *metadata,uint32_t capacity,uint32_t *count){
 (void)fs;(void)dir;if(!first_capacity)first_capacity=capacity;
 *count=item_count<capacity?item_count:capacity;
 for(uint32_t i=0;i<*count;i++){entries[i].id=i;metadata[i].id=i+100;}
 return true;
}
''' + body + r'''
static void run(uint32_t count,uint32_t expected_first){
 vfs_file_t f={0};f.entry.fat.entry.is_directory=true;item_count=count;first_capacity=0;calls=0;fail_call=0;
 assert(vfs_load_fat_dir_cache(&f));assert(first_capacity==expected_first);
 assert(f.dir_cache_count==count && f.dir_cache_loaded);
 for(uint32_t i=0;i<count;i++)assert(f.dir_cache[i].id==i && f.dir_metadata[i].id==i+100);
 vfs_drop_dir_cache(&f);assert(!live);
}
int main(void){
 uint32_t expected=BLESK_WINE_LOW_RAM_EXPERIMENT?16U:128U;
 run(0,expected);run(15,expected);run(16,expected);run(129,expected);
 physical_top=128U<<20;run(1,128);
 physical_top=64U<<20;vfs_file_t f={0};f.entry.fat.entry.is_directory=true;
 item_count=1;calls=0;fail_call=2;assert(!vfs_load_fat_dir_cache(&f));assert(!live && !f.dir_cache_loaded);
 puts("PASS directory cache small/large/exact-boundary metadata and allocation cleanup");
}
'''
with tempfile.TemporaryDirectory(prefix='bk-vfs-dir-') as temp:
    path = Path(temp)
    (path / 'test.c').write_text(code, encoding='utf-8')
    for experimental in (0, 1):
        subprocess.run(['gcc', '-O2', '-Wall', '-Wextra', '-Werror',
                        '-fsanitize=address,undefined', '-fno-pie', '-no-pie',
                        f'-DBLESK_WINE_LOW_RAM_EXPERIMENT={experimental}',
                        str(path / 'test.c'), '-o', str(path / 'test')], check=True)
        subprocess.run([str(path / 'test')], check=True)

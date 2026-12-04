#!/usr/bin/env python3
"""Check production VFS dirty-span writeback logic with a mocked durable backend."""
from pathlib import Path
import subprocess
import tempfile

root=Path(__file__).resolve().parents[2]
source=(root/"kernel/drivers/core/vfs.c").read_text()
if "static void vfs_cache_note_write(" not in source:
    print("SKIP: apply rdc-vfs-dirty-range-experimental.patch before running this candidate test")
    raise SystemExit(0)
def function(signature):
    start=source.index(signature)
    return source[start:source.index("\n}",start)+2]+"\n"
parts=function("static void vfs_cache_note_write(")+function("static bool vfs_flush_file(vfs_file_t *file) {")+function("static bool vfs_truncate_internal(")
code=r'''
#include <stdint.h>
#include <stdbool.h>
#include <stdio.h>
#include <string.h>
#include <assert.h>
#define VFS_FILE_REMOTE 2
#define VFS_FILE_FAT 0
#define FAT_TYPE_BFS4 4
#define VFS_MAX_OPEN_FILES 1
#define VFS_FILE_POSITION_MAX 0x7fffffffU
#define VFS_WRITE_CACHE_LIMIT (64U*1024U*1024U)
#define kmemset memset
#define kprintf(...) ((void)0)
typedef struct {unsigned type;} fat_fs_t;
typedef struct {unsigned size;} mapping_t;
typedef mapping_t vfs_shared_mapping_t;
typedef struct {
 bool used,unlinked,cache_loaded,cache_dirty,cache_append_only;
 unsigned source,flags,offset,cache_size,cache_persisted_size;
 unsigned cache_dirty_first,cache_dirty_end;
 unsigned char *cache;char path[32];
 struct {struct {struct {unsigned size;} entry;} fat;} entry;
} vfs_file_t;
static vfs_file_t g_files[1];
static unsigned char disk[8192],cache[8192];
static unsigned g_vfs_dirty_files, disk_size, full_calls, partial_calls, append_calls, last_offset,last_count,fs_type=4;
static bool fail_io;
static const char *g_vfs_last_error;
static vfs_shared_mapping_t *vfs_shared_for_file(vfs_file_t *f){(void)f;return NULL;}
static bool vfs_shared_sync(vfs_shared_mapping_t *m){(void)m;return false;}
static bool vfs_select_fat(const char *p,fat_fs_t *f,const char **inner){f->type=fs_type;*inner=p;return true;}
static const char *fat_last_error(void){return "mock error";}
static bool fat_write_path(fat_fs_t *f,const char *p,const void *data,unsigned size){
 (void)f;(void)p;++full_calls;if(fail_io)return false;
 memcpy(disk,data,size);disk_size=size;return true;
}
static bool fat_append_path(fat_fs_t *f,const char *p,const unsigned char *data,unsigned old,unsigned size){
 (void)f;(void)p;++append_calls;if(fail_io)return false;
 assert(old==disk_size);memcpy(disk+old,data+old,size-old);disk_size=size;return true;
}
static bool bfs4_write_at(fat_fs_t *f,const char *p,unsigned offset,const void *data,unsigned count){
 (void)f;(void)p;++partial_calls;last_offset=offset;last_count=count;
 if(fail_io)return false;
 assert(offset+count<=disk_size);memcpy(disk+offset,data,count);return true;
}
static void vfs_private_invalidate(const char *p){(void)p;}
static void vfs_refresh_path_handles(const char *p,vfs_file_t *f){(void)p;(void)f;}
static bool vfs_fd_identity(int fd,uint64_t *d,uint64_t *i){(void)fd;*d=1;*i=1;return true;}
static bool vfs_page_resize_allowed(uint64_t d,uint64_t i,unsigned n){(void)d;(void)i;(void)n;return true;}
static bool vfs_flags_writable(unsigned f){return f==2;}
static bool vfs_stream_file(vfs_file_t *f,unsigned n){(void)f;(void)n;return false;}
static bool vfs_sync_path(const char *p,vfs_file_t *f){(void)p;(void)f;return true;}
static void vfs_drop_cache(vfs_file_t *f){(void)f;}
static bool bfs4_resize(fat_fs_t *f,const char *p,unsigned n){(void)f;(void)p;(void)n;return false;}
static bool vfs_cache_load(vfs_file_t *f,bool write){(void)write;return f->cache_loaded;}
static bool vfs_cache_reserve(vfs_file_t *f,unsigned n,unsigned lim){(void)f;return n<=lim && n<=sizeof cache;}
'''+parts+r'''
static void reset(void){
 memset(g_files,0,sizeof g_files);memset(disk,0x31,sizeof disk);memcpy(cache,disk,sizeof disk);
 disk_size=4096;g_vfs_dirty_files=full_calls=partial_calls=append_calls=0;
 fail_io=false;fs_type=4;
 vfs_file_t *f=g_files;f->used=f->cache_loaded=f->cache_append_only=true;f->flags=2;
 f->cache=cache;f->cache_size=f->cache_persisted_size=disk_size;
}
static void write_byte(unsigned pos,unsigned char value){
 vfs_file_t *f=g_files;
 vfs_cache_note_write(f,pos,pos+1);
 cache[pos]=value;
 if(pos<f->cache_persisted_size)f->cache_append_only=false;
 if(!f->cache_dirty)++g_vfs_dirty_files;
 f->cache_dirty=true;
 if(pos>=f->cache_size)f->cache_size=pos+1;
}
int main(void){
 vfs_file_t *f=g_files;
 reset();write_byte(100,0x45);write_byte(130,0x46);
 assert(vfs_flush_file(f)&&partial_calls==1&&full_calls==0&&last_offset==100&&last_count==31);
 assert(!memcmp(disk,cache,disk_size)&&!f->cache_dirty&&!g_vfs_dirty_files);
 write_byte(400,0x52);assert(vfs_flush_file(f)&&last_offset==400&&last_count==1);
 reset();write_byte(200,0x45);fail_io=true;
 assert(!vfs_flush_file(f)&&f->cache_dirty&&g_vfs_dirty_files==1&&full_calls==0);
 fail_io=false;assert(vfs_flush_file(f)&&!memcmp(cache,disk,disk_size));
 reset();write_byte(200,0x45);fs_type=3;
 assert(vfs_flush_file(f)&&full_calls==1&&partial_calls==0);
 reset();assert(vfs_truncate_internal(0,2000));assert(vfs_truncate_internal(0,4096));
 write_byte(100,0x43);assert(vfs_flush_file(f)&&full_calls==1&&partial_calls==0);
 assert(!memcmp(disk,cache,disk_size));for(unsigned i=2000;i<4096;i++)assert(!disk[i]);
 reset();write_byte(4096,0x61);assert(vfs_flush_file(f)&&append_calls==1&&disk_size==4097);
 reset();write_byte(100,0x61);write_byte(4096,0x62);
 assert(vfs_flush_file(f)&&full_calls==1&&partial_calls==0&&disk_size==4097);
 reset();write_byte(0,0x52);write_byte(4095,0x52);
 assert(vfs_flush_file(f)&&full_calls==1&&partial_calls==0);
 puts("PASS VFS dirty span: overwrite, coalescing, retry, truncate/regrow, append, non-BFS and full-span fallback");
}
'''
with tempfile.TemporaryDirectory(prefix="bk-vfs-dirty-span-") as tmp:
    p=Path(tmp);(p/"test.c").write_text(code)
    subprocess.run(["gcc","-O2","-Wall","-Wextra","-Werror",str(p/"test.c"),"-o",str(p/"test")],check=True)
    subprocess.run([str(p/"test")],check=True)

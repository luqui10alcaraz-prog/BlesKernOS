#!/usr/bin/env python3
"""Exercise the real confined-open path with a controlled VFS model."""
from pathlib import Path
import subprocess
import tempfile

root=Path(__file__).resolve().parents[2]
source=(root/'kernel/drivers/core/vfs.c').read_text(encoding='utf-8')
start=source.index('static bool vfs_resolve_confined(')
page=source.index('bool vfs_listdir_page_confined(',start)
after=source.index('bool vfs_mkdir_confined(',page)
body=source[start:page]+source[after:source.index('\nint vfs_open(',after)]
code=r'''
#include <assert.h>
#include <stdint.h>
#include <stdbool.h>
#include <string.h>
#include <stdio.h>
#define VFS_MAX_PATH 260
#define VFS_O_RDONLY 1U
#define VFS_O_WRONLY 2U
#define VFS_O_RDWR 3U
#define VFS_O_CREATE 0x10U
#define VFS_O_TRUNC 0x20U
#define VFS_O_DIRECTORY 0x40U
#define VFS_O_EXCL 0x80U
#define VFS_NODE_DIR 2
#define kstrlen strlen
#define kstrncmp strncmp
#define kmemcpy memcpy
typedef struct { int type; } vfs_dir_entry_t;
static unsigned opens;
static bool vfs_normalize_path(const char *path,char *out) {
    if (!strcmp(path,"/share/escape")) strcpy(out,"/private/secret");
    else if (!strcmp(path,"/share/sibling")) strcpy(out,"/share-other/file");
    else if (!strcmp(path,"/share/internal")) strcpy(out,"/share/sub/file");
    else strcpy(out,path);
    return true;
}
static bool vfs_normalize_nofollow(const char *path,char *out) {
    return vfs_normalize_path(path,out);
}
static bool vfs_stat(const char *path,vfs_dir_entry_t *out) {
    if (strcmp(path,"/share")) return false;
    out->type=VFS_NODE_DIR;return true;
}
static int vfs_open(const char *path,uint32_t flags) { (void)path;(void)flags;return ++opens; }
static bool vfs_fd_identity(int fd,uint64_t *device,uint64_t *inode) {
    *device=1;*inode=(uint64_t)fd;return true;
}
static bool vfs_close(int fd) {(void)fd;return true;}
static bool vfs_listdir(const char *path,vfs_dir_entry_t *e,uint32_t n,uint32_t *count) {
    (void)path;(void)e;(void)n;*count=0;return true;
}
static bool vfs_mkdir(const char *path) {return !strcmp(path,"/share/new");}
static bool vfs_remove(const char *path) {return !strcmp(path,"/share/new");}
'''+body+r'''
int main(void) {
    assert(vfs_open_confined("/share","file",VFS_O_RDONLY)==1);
    assert(vfs_open_confined("/share","internal",VFS_O_RDONLY)==2);
    assert(vfs_open_confined("/share","",VFS_O_RDONLY|VFS_O_DIRECTORY)==3);
    assert(vfs_open_confined("/share","escape",VFS_O_RDONLY)<0);
    assert(vfs_open_confined("/share","sibling",VFS_O_RDONLY)<0);
    assert(vfs_open_confined("/share","../private",VFS_O_RDONLY)<0);
    assert(vfs_open_confined("/share","dir/../private",VFS_O_RDONLY)<0);
    assert(vfs_open_confined("/share","/private",VFS_O_RDONLY)<0);
    assert(vfs_open_confined("/share","dir//file",VFS_O_RDONLY)<0);
    assert(vfs_open_confined("/share","dir/",VFS_O_RDONLY)<0);
    assert(vfs_open_confined("/share","dir\\file",VFS_O_RDONLY)<0);
    assert(vfs_open_confined("/share","disk:file",VFS_O_RDONLY)<0);
    assert(vfs_open_confined("/share","",VFS_O_RDONLY)<0);
    assert(vfs_open_confined("/","file",VFS_O_RDONLY)<0);
    assert(vfs_open_confined("/share","file",0x80000001U)<0);
    uint32_t count=999;vfs_dir_entry_t entries[1];
    assert(vfs_listdir_confined("/share","",entries,1,&count) && count==0);
    assert(!vfs_listdir_confined("/share","escape",entries,1,&count));
    assert(vfs_mkdir_confined("/share","new"));
    assert(!vfs_mkdir_confined("/share","../outside"));
    assert(!vfs_mkdir_confined("/share",""));
    assert(vfs_remove_confined("/share","new"));
    assert(!vfs_remove_confined("/share","../outside"));
    assert(opens==3);
    puts("PASS confined-open lexical, symlink and sibling-prefix checks");
}
'''
with tempfile.TemporaryDirectory() as directory:
    path=Path(directory)/'test.c';path.write_text(code,encoding='utf-8')
    binary=path.with_suffix('')
    subprocess.run(['gcc','-std=c11','-Wall','-Wextra','-Werror',
        '-fsanitize=address,undefined','-fno-pie','-no-pie',str(path),'-o',str(binary)],check=True)
    subprocess.run([str(binary)],check=True)

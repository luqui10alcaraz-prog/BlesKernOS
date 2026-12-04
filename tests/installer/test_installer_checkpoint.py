#!/usr/bin/env python3
"""Check the installer's target checkpoint and error propagation."""
from pathlib import Path
import subprocess
import tempfile

root=Path(__file__).resolve().parents[2]
source=(root/'kernel/setup/installer.c').read_text()
helper=source[source.index('static bool installer_sync_target('):
              source.index('static uint32_t installer_stage_elapsed(')]
code=r'''
#include <stdbool.h>
#include <string.h>
#include <stdio.h>
typedef struct {const char *name;} installer_target_t;
typedef struct {int type;} fat_fs_t;
#define FAT_TYPE_BFS4 4
static bool flush_ok, mount_ok, sync_ok;
static int fs_type, calls;
static bool vfs_sync_all(void){calls=calls*10+1;return flush_ok;}
static bool fat_mount_named(fat_fs_t *fs,const char *name){
 calls=calls*10+2;if(strcmp(name,"ata0"))return false;fs->type=fs_type;return mount_ok;
}
static bool bfs4_sync(fat_fs_t *fs){calls=calls*10+3;return fs->type==4 && sync_ok;}
'''+helper+r'''
int main(void){
 installer_target_t t={"ata0"};
 flush_ok=mount_ok=sync_ok=true;fs_type=4;calls=0;
 if(!installer_sync_target(&t)||calls!=123)return 1;
 calls=0;flush_ok=false;if(installer_sync_target(&t)||calls!=1)return 2;
 calls=0;flush_ok=true;mount_ok=false;if(installer_sync_target(&t)||calls!=12)return 3;
 calls=0;mount_ok=true;sync_ok=false;if(installer_sync_target(&t)||calls!=123)return 4;
 calls=0;fs_type=1;if(!installer_sync_target(&t)||calls!=12)return 5;
 calls=0;if(installer_sync_target(NULL)||calls)return 6;
 puts("PASS installer target checkpoint and error propagation");
}
'''
with tempfile.TemporaryDirectory(prefix='bk-installer-checkpoint-') as temp:
    c=Path(temp)/'test.c';binary=Path(temp)/'test';c.write_text(code)
    subprocess.run(['gcc','-std=c99','-Wall','-Wextra','-Werror',str(c),'-o',str(binary)],check=True)
    subprocess.run([str(binary)],check=True)

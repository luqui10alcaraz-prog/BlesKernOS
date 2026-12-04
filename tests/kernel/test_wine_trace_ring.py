#!/usr/bin/env python3
"""Exercise the production RAM trace ring and exclusive, partial-write export."""
from pathlib import Path
import subprocess
import tempfile

root = Path(__file__).resolve().parents[2]
source = (root / 'kernel/console/vga.c').read_text(encoding='utf-8')
ring = source[source.index('#define VGA_TRACE_CAPACITY'):
              source.index('static void com1_log_capture')]
program = r'''
#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#define VFS_O_WRONLY 2
#define VFS_O_CREATE 16
#define VFS_O_EXCL 128
#define KSPINLOCK_INITIALIZER 0
typedef unsigned kspinlock_t;
static unsigned kspin_lock_irqsave(kspinlock_t *p){(void)p;return 0;}
static void kspin_unlock_irqrestore(kspinlock_t *p,unsigned f){(void)p;(void)f;}
static char file_data[65536];
static unsigned file_size;
static bool file_exists, fail_write;
static int vfs_open(const char *p,unsigned f){
 assert(!strcmp(p,"/TRACE.TXT"));assert(f==(VFS_O_WRONLY|VFS_O_CREATE|VFS_O_EXCL));
 if(file_exists)return -1;
 file_exists=true;file_size=0;return 3;
}
static int vfs_write(int fd,const void *p,unsigned n){
 assert(fd==3);if(fail_write)return -1;if(n>101)n=101;
 memcpy(file_data+file_size,p,n);file_size+=n;return (int)n;
}
static bool vfs_close(int fd){assert(fd==3);return true;}
''' + ring + r'''
int main(void){
 uint32_t size,lost;bool active;
 assert(!trace_capture('x'));vga_trace_status(&size,&lost,&active);assert(!size&&!active);
 assert(vga_trace_start(false));
 for(unsigned i=0;i<65536+123;i++)assert(!trace_capture((char)(i%251)));
 vga_trace_status(&size,&lost,&active);assert(active&&size==65536&&lost==123);
 assert(vga_trace_save("/TRACE.TXT",&size,&lost));
 assert(size==65536&&lost==123&&file_size==65536);
 for(unsigned i=0;i<65536;i++)assert((unsigned char)file_data[i]==(i+123)%251);
 assert(!trace_capture('x'));vga_trace_status(&size,&lost,&active);assert(!active&&size==65536);
 assert(!vga_trace_save("/TRACE.TXT",&size,&lost));assert(file_size==65536);
 file_exists=false;fail_write=true;assert(!vga_trace_save("/TRACE.TXT",&size,&lost));
 vga_trace_status(&size,&lost,&active);assert(!active&&size==65536&&lost==123);
 file_exists=false;fail_write=false;assert(vga_trace_save("/TRACE.TXT",&size,&lost));
 assert(file_size==65536);assert(vga_trace_start(true));assert(trace_capture('q'));
 assert(vga_trace_start(false));
 vga_trace_status(&size,&lost,&active);assert(active&&!size&&!lost);
 puts("PASS diagnostic ring: wrap, order, exclusive export, short writes, failure retention");
}
'''
with tempfile.TemporaryDirectory(prefix='bk-wine-trace-') as folder:
    folder = Path(folder)
    (folder / 'test.c').write_text(program, encoding='utf-8')
    subprocess.run(['gcc', '-O2', '-Wall', '-Wextra', '-Werror',
                    str(folder / 'test.c'), '-o', str(folder / 'test')], check=True)
    subprocess.run([str(folder / 'test')], check=True)

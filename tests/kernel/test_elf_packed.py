#!/usr/bin/env python3
"""Exercise the actual inflater/native gzip transport, including corrupt input."""
from pathlib import Path
import gzip
import struct
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[2]
inflate = '\n'.join(line for line in (ROOT/'kernel/libc/inflate.c').read_text().splitlines()
                    if not line.startswith('#include'))
packed = '\n'.join(line for line in (ROOT/'kernel/exec/elf_packed.h').read_text().splitlines()
                   if not line.startswith('#include'))
code = r'''
#include <assert.h>
#include <stdint.h>
#include <stdbool.h>
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
static bool oom;
static unsigned allocations, frees;
static void *kmalloc(size_t n){allocations++;return oom?NULL:malloc(n);}
static void kfree(void *p){if(p)frees++;free(p);}
''' + inflate + '\n' + packed + '\n' + r'''
static uint8_t *read_file(const char *name, uint32_t *size){
 FILE *f=fopen(name,"rb");assert(f);assert(!fseek(f,0,SEEK_END));long n=ftell(f);assert(n>0);
 rewind(f);uint8_t *b=malloc(n);assert(b);assert(fread(b,1,n,f)==(size_t)n);fclose(f);*size=n;return b;
}
static void check(const uint8_t *input,uint32_t n,const uint8_t *raw,uint32_t raw_n,int wanted){
 uint8_t *original=malloc(n);assert(original);memcpy(original,input,n);void *file=original;
 const char *error=NULL;unsigned a=allocations,f=frees;uint32_t size=n;
 bool ok=elf_unpack_native_file(&file,&size,&error);
 if(wanted>=0)assert(ok==(bool)wanted);
 if(ok){
  if(input[0]==0x1f && n>=2 && input[1]==0x8b){
   assert(file!=original && size==raw_n && !memcmp(file,raw,raw_n));
   assert(allocations==a+1 && frees==f+1);
  }else{assert(file==original && size==n && allocations==a && frees==f);}
 }else{assert(file==original && size==n && error);}
 kfree(file);
}
int main(int argc,char **argv){
 assert(argc==3);uint32_t raw_n,n;uint8_t *raw=read_file(argv[1],&raw_n),*gz=read_file(argv[2],&n);
 if(raw[4]!=1 || raw[5]!=1 || raw[16]!=1 || raw[18]!=3){
  check(gz,n,raw,raw_n,0);free(raw);free(gz);return 0;
 }
 uint8_t *old=malloc(raw_n);assert(old);
 assert(inflate_gzip(gz,n,old,raw_n)==(int32_t)raw_n && !memcmp(old,raw,raw_n));free(old);
 check(raw,raw_n,raw,raw_n,1);check(gz,n,raw,raw_n,1);
 oom=true;check(gz,n,raw,raw_n,0);oom=false;
 uint8_t *bad=malloc(n*2+64);assert(bad);
 for(unsigned cut=2;cut<18;cut++)check(gz,cut,raw,raw_n,0);
 memcpy(bad,gz,n);bad[2]=0;check(bad,n,raw,raw_n,0);
 memcpy(bad,gz,n);bad[3]=0x20;check(bad,n,raw,raw_n,0);
 memcpy(bad,gz,n);memset(bad+n-4,0,4);check(bad,n,raw,raw_n,0);
 memcpy(bad,gz,n);memset(bad+n-4,0xff,4);check(bad,n,raw,raw_n,0);
 memcpy(bad,gz,n);bad[n-8]^=0x80;check(bad,n,raw,raw_n,0);
 memcpy(bad,gz,n);bad[n-4]^=1;check(bad,n,raw,raw_n,0);
 /* Valid deflate plus hidden bytes or a second identical member is rejected. */
 memcpy(bad,gz,n-8);bad[n-8]=0;memcpy(bad+n-7,gz+n-8,8);check(bad,n+1,raw,raw_n,0);
 memcpy(bad,gz,n);memcpy(bad+n,gz,n);check(bad,n*2,raw,raw_n,0);
 uint32_t seed=0x12ab45;
 for(unsigned i=0;i<2000;i++){
  memcpy(bad,gz,n);seed=seed*1664525U+1013904223U;unsigned at=2+seed%(n-2);
  seed=seed*1664525U+1013904223U;bad[at]^=1U<<(seed%8);
  check(bad,n,raw,raw_n,-1);
 }
 free(bad);free(gz);free(raw);
 puts("PASS native ELF gzip: exact roundtrip/plain passthrough/OOM/header/CRC/ISIZE/truncation/trailing/members/2000 corruptions");
}
'''
with tempfile.TemporaryDirectory(prefix='bk-elf-packed-') as temporary:
    folder = Path(temporary)
    (folder/'test.c').write_text(code)
    subprocess.run(['gcc','-O2','-Wall','-Wextra','-Werror','-fsanitize=address,undefined',
                    '-fno-omit-frame-pointer',str(folder/'test.c'),'-o',str(folder/'test')],check=True)
    raw = bytearray(52)
    raw[:7] = b'\x7fELF\x01\x01\x01'
    struct.pack_into('<HHI',raw,16,1,3,1)
    raw += bytes(range(256))*64 + b'BlesKernOS native packed module '*4096
    (folder/'raw').write_bytes(raw)
    for level in (0,1,6,9):
        (folder/'gzip').write_bytes(gzip.compress(raw,compresslevel=level,mtime=0))
        subprocess.run([str(folder/'test'),str(folder/'raw'),str(folder/'gzip')],check=True)
    for offset,value in ((4,2),(5,2),(16,2),(18,62)):
        invalid=bytearray(raw);invalid[offset]=value
        (folder/'raw').write_bytes(invalid)
        (folder/'gzip').write_bytes(gzip.compress(invalid,mtime=0))
        subprocess.run([str(folder/'test'),str(folder/'raw'),str(folder/'gzip')],check=True)

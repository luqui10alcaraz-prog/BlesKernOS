#!/usr/bin/env python3
"""Exercise production AML/FADT parsing and S5 I/O; no privileged host writes."""
from pathlib import Path
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[2]
source = (ROOT / 'kernel/arch/x86/acpi_pm.c').read_text()


def function(signature):
    begin = source.index(signature)
    return source[begin:source.index('\n}', begin) + 2] + '\n'


code = r'''
#define _GNU_SOURCE
#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <stdarg.h>
#include <stdlib.h>
#include <sys/mman.h>
static uint8_t *firmware;
static const uint8_t *chosen_fadt;
static unsigned writes,reads,delays,disable_irq,flushes,smi_after;
static uint16_t reg_a,reg_b,port_a,port_b,smi_port,write_port[8],write_value[8];
static bool mm_firmware_range_valid(uint32_t address,uint32_t size) {
    return size && address>=(uintptr_t)firmware &&
           (uint64_t)address+size<=(uintptr_t)firmware+4096;
}
static const uint8_t *pm_find_fadt(void){return chosen_fadt;}
static void kprintf(const char *f,...){(void)f;}
static uint16_t pm_inw(uint16_t p) {
    reads++;
    if(smi_after && reads>=smi_after)reg_a|=1;
    assert(p==port_a || (port_b && p==port_b));
    return p==port_a?reg_a:reg_b;
}
static void outb(uint16_t p,uint8_t v){assert(p==smi_port&&v==0xa1);writes++;}
static void io_wait(void){delays++;}
static void cli(void){disable_irq++;}
static void pic_outw(uint16_t p,uint16_t v) {
    assert(writes<8);write_port[writes]=p;write_value[writes++]=v;
}
'''
for sig in ['static uint32_t pm_u32(', 'static bool pm_checksum(', 'static const uint8_t *pm_table(']:
    code += function(sig)
body = source[source.index('typedef struct {\n    uint16_t control_a'):]
body = body.replace(function('static uint16_t pm_inw('), '')
body = body.replace('__asm__ volatile("wbinvd":::"memory");', 'flushes++;')
code += body
code += r'''
static void put32(uint8_t *p,uint32_t n){for(unsigned i=0;i<4;i++)p[i]=n>>(i*8);}
static void checksum(uint8_t *p,unsigned n){p[9]=0;uint8_t s=0;for(unsigned i=0;i<n;i++)s+=p[i];p[9]=-s;}
static void dsdt(const uint8_t *aml,unsigned n) {
    memset(firmware,0,4096);memcpy(firmware,"DSDT",4);put32(firmware+4,36+n);
    memcpy(firmware+36,aml,n);checksum(firmware,36+n);
}
static void fadt(uint8_t *f) {
    memset(f,0,244);memcpy(f,"FACP",4);put32(f+4,116);put32(f+40,(uintptr_t)firmware);
    put32(f+64,port_a=0x1804);put32(f+68,port_b=0x1904);f[89]=2;
    put32(f+48,smi_port=0xb2);f[52]=0xa1;
}
static void reset_io(void){writes=reads=delays=disable_irq=flushes=smi_after=0;reg_a=0x4101;reg_b=0x8001;}
static const uint8_t valid[]={8,'_','S','5','_',0x12,8,4,0x0a,5,0x0a,6,0,0};
static void aml_tests(void) {
    pm_s5_t s={0};bool found;
    const uint8_t *p;const uint8_t *body,*end;uint64_t value;
    uint8_t bytes[256];
    dsdt(valid,sizeof(valid));uint8_t f[244];fadt(f);
    assert(pm_s5_parse(f,&s)&&s.type_a==5&&s.type_b==6&&s.control_a==0x1804&&s.control_b==0x1904);
    // All AML integer widths, including Zero/One; ones is rejected as a sleep value.
    for(unsigned width=0;width<5;width++) {
        static const uint8_t op[]={1,0x0a,0x0b,0x0c,0x0e};static const unsigned size[]={0,1,2,4,8};
        uint8_t a[]={8,'_','S','5','_',0x12,0,2,0,0,0,0,0,0,0,0,0,0,0,0,0};
        a[8]=op[width];if(size[width])a[9]=7;
        unsigned n=9+size[width];a[n++]=0;a[6]=n-6;
        dsdt(a,n);assert(pm_s5_parse(f,&s)&&s.type_a==(width?7:1)&&s.type_b==0);
    }
    // Explicit root names and Scope(\\) also work.
    bytes[0]=8;bytes[1]='\\';memcpy(bytes+2,valid+1,sizeof(valid)-1);
    dsdt(bytes,sizeof(valid)+1);assert(pm_s5_parse(f,&s));
    bytes[0]=0x10;bytes[1]=sizeof(valid)+3;bytes[2]='\\';bytes[3]=0;memcpy(bytes+4,valid,sizeof(valid));
    dsdt(bytes,sizeof(valid)+4);assert(pm_s5_parse(f,&s));
    // Valid two-, three- and four-byte PkgLength encodings, not a fixed-size
    // "find _S5" offset. Reserved lead bits and truncated variants fail below.
    for(unsigned extra=1;extra<=3;extra++) {
        unsigned length=extra+1+2+80+sizeof(valid);
        bytes[0]=0x10;bytes[1]=(extra<<6)|(length&15);
        for(unsigned j=0;j<extra;j++)bytes[2+j]=length>>(4+j*8);
        unsigned body_start=2+extra;bytes[body_start]='\\';bytes[body_start+1]=0;
        memset(bytes+body_start+2,0xa3,80);memcpy(bytes+body_start+82,valid,sizeof(valid));
        dsdt(bytes,length+1);assert(pm_s5_parse(f,&s));
    }
    // Typical root firmware declarations before a static root sleep object.
    const uint8_t prelude[]={0x5b,0x80,'P','M','I','O',1,0x0b,0,0x18,0x0a,0x80,
        0x5b,1,'L','O','C','K',0,0x5b,2,'E','V','N','T'};
    memcpy(bytes,prelude,sizeof(prelude));memcpy(bytes+sizeof(prelude),valid,sizeof(valid));
    dsdt(bytes,sizeof(prelude)+sizeof(valid));assert(pm_s5_parse(f,&s));
    // A matching byte pattern inside a Buffer, String, Method, Package, Device,
    // non-root Scope or Field must never be mistaken for a root _S5 object.
    bytes[0]=8;memcpy(bytes+1,"FAKE",4);bytes[5]=0x11;bytes[6]=sizeof(valid)+2;bytes[7]=0;memcpy(bytes+8,valid,sizeof(valid));
    dsdt(bytes,sizeof(valid)+8);assert(!pm_s5_parse(f,&s));
    bytes[5]=0x12;dsdt(bytes,sizeof(valid)+8);assert(!pm_s5_parse(f,&s));
    bytes[5]=0x0d;memcpy(bytes+6,valid,sizeof(valid));bytes[6+sizeof(valid)]=0;
    dsdt(bytes,sizeof(valid)+7);assert(!pm_s5_parse(f,&s));
    bytes[0]=0x14;bytes[1]=sizeof(valid)+6;memcpy(bytes+2,"FAKE",4);bytes[6]=0;memcpy(bytes+7,valid,sizeof(valid));
    dsdt(bytes,sizeof(valid)+7);assert(!pm_s5_parse(f,&s));
    bytes[0]=0x10;bytes[1]=sizeof(valid)+5;memcpy(bytes+2,"_SB_",4);memcpy(bytes+6,valid,sizeof(valid));
    dsdt(bytes,sizeof(valid)+6);assert(!pm_s5_parse(f,&s));
    bytes[0]=0x5b;bytes[1]=0x82;bytes[2]=sizeof(valid)+5;memcpy(bytes+3,"DEV0",4);memcpy(bytes+7,valid,sizeof(valid));
    dsdt(bytes,sizeof(valid)+7);assert(!pm_s5_parse(f,&s));
    bytes[1]=0x81;dsdt(bytes,sizeof(valid)+7);assert(!pm_s5_parse(f,&s));
    // Unsupported dynamic declarations cannot turn into guessed static values.
    bytes[0]=0xa0;bytes[1]=sizeof(valid)+2;bytes[2]=1;memcpy(bytes+3,valid,sizeof(valid));
    dsdt(bytes,sizeof(valid)+3);assert(!pm_s5_parse(f,&s));
    memcpy(bytes,valid,sizeof(valid));memcpy(bytes+sizeof(valid),valid,sizeof(valid));
    dsdt(bytes,sizeof(valid)*2);assert(!pm_s5_parse(f,&s));
    memcpy(bytes,valid,sizeof(valid));bytes[9]=8;dsdt(bytes,sizeof(valid));assert(!pm_s5_parse(f,&s));
    bytes[9]=5;bytes[7]=1;dsdt(bytes,sizeof(valid));assert(!pm_s5_parse(f,&s));
    dsdt(valid,sizeof(valid));firmware[9]++;assert(!pm_s5_parse(f,&s));
    dsdt(valid,sizeof(valid));firmware[0]='X';checksum(firmware,36+sizeof(valid));assert(!pm_s5_parse(f,&s));
    dsdt(valid,sizeof(valid));put32(f+40,0xdead0000);assert(!pm_s5_parse(f,&s));fadt(f);
    // Malformed/truncated packages and every input prefix stay bounded.
    for(unsigned n=0;n<sizeof(valid);n++){dsdt(valid,n);assert(!pm_s5_parse(f,&s));}
    const uint8_t longpkg[]={0x44,0x01,0,0,0};p=longpkg;
    assert(!pm_aml_package(&p,longpkg+sizeof(longpkg),&body,&end));
    const uint8_t reserved[]={0x70,0x00};p=reserved;
    assert(!pm_aml_package(&p,reserved+sizeof(reserved),&body,&end));
    const uint8_t qi[]={0x0e,1,2,3,4,5,6,7,8};p=qi;
    assert(pm_aml_integer(&p,qi+sizeof(qi),&value)&&value==0x0807060504030201ULL);
    for(unsigned n=0;n<sizeof(qi);n++){p=qi;assert(!pm_aml_integer(&p,qi+n,&value));}
    // Random malformed AML under ASan/UBSan: inputs are genuinely heap-bounded.
    uint32_t random=1;
    for(unsigned i=0;i<40000;i++) {
        unsigned n=i%128;uint8_t *fuzz=malloc(n?n:1);
        assert(fuzz);
        for(unsigned j=0;j<n;j++){random=random*1664525+1013904223;fuzz[j]=random>>24;}
        found=false;(void)pm_aml_walk(fuzz,fuzz+n,0,0,&s,&found);free(fuzz);
    }
}
static void fadt_tests(void) {
    uint8_t f[244];pm_s5_t s={0};fadt(f);dsdt(valid,sizeof(valid));
    f[89]=1;assert(!pm_s5_parse(f,&s));fadt(f);
    put32(f+64,0);assert(!pm_s5_parse(f,&s));fadt(f);
    put32(f+64,65535);assert(!pm_s5_parse(f,&s));fadt(f);
    put32(f+68,0);assert(pm_s5_parse(f,&s)&&!s.control_b);fadt(f);
    put32(f+112,1<<20);assert(!pm_s5_parse(f,&s));fadt(f);
    put32(f+48,0x10000);assert(!pm_s5_parse(f,&s));fadt(f);
    // Extended GAS and X_DSDT take precedence, including rejection of a bad GAS.
    put32(f+4,244);f[172]=1;f[173]=16;f[175]=2;put32(f+176,0x2404);
    put32(f+140,(uintptr_t)firmware);put32(f+40,0xdead0000);
    assert(pm_s5_parse(f,&s)&&s.control_a==0x2404);
    f[172]=0;assert(!pm_s5_parse(f,&s));f[172]=1;
    f[174]=1;assert(!pm_s5_parse(f,&s));f[174]=0;
    f[175]=3;assert(!pm_s5_parse(f,&s));f[175]=2;
    put32(f+180,1);assert(!pm_s5_parse(f,&s));put32(f+180,0);
    put32(f+144,1);assert(!pm_s5_parse(f,&s));
}
static void io_tests(void) {
    uint8_t f[244];fadt(f);dsdt(valid,sizeof(valid));chosen_fadt=f;reset_io();
    assert(acpi_poweroff());assert(writes==4&&disable_irq==1&&flushes==1);
    assert(write_port[0]==port_a&&write_value[0]==0x5501);
    assert(write_port[1]==port_b&&write_value[1]==0x9801);
    assert(write_port[2]==port_a&&write_value[2]==0x7501);
    assert(write_port[3]==port_b&&write_value[3]==0xb801);
    reset_io();reg_a=0;smi_after=4;
    pm_s5_t s={0};assert(pm_s5_parse(f,&s)&&pm_s5_enable(&s));assert(writes==1&&delays==2);
    reset_io();reg_a=0;assert(!pm_s5_enable(&s));assert(writes==1&&delays==2000000&&disable_irq==0);
    reset_io();reg_a=0;s.smi=0;assert(!pm_s5_enable(&s)&&!writes);
    reset_io();f[89]=1;assert(!acpi_poweroff()&&!writes&&!reads&&!disable_irq);
    chosen_fadt=0;assert(!acpi_poweroff()&&!writes);
}
int main(void) {
    firmware=mmap(0,4096,PROT_READ|PROT_WRITE,MAP_PRIVATE|MAP_ANONYMOUS|MAP_32BIT,-1,0);
    assert(firmware!=MAP_FAILED&&(uintptr_t)firmware<UINT32_MAX);
    aml_tests();fadt_tests();io_tests();munmap(firmware,4096);
    puts("PASS: static root _S5 / bounded AML, FADT/GAS/DSDT validation, SCI timeout and PM1A/B write ordering");
}
'''

# The GUI must use the syscall bridge, including the storage flush in the API.
deskbar = (ROOT / 'system/desktop/deskbar.c').read_text()
poweroff = deskbar[deskbar.index('static void deskbar_power_off('):]
poweroff = poweroff[:poweroff.index('\n}')]
assert 'bk_sys_shutdown();' in poweroff and 'deskbar_outw' not in deskbar
assert 'cli();' not in poweroff and 'outw(' not in poweroff
api = (ROOT / 'kernel/api/api.c').read_text()
shutdown = api[api.index('void bk_sys_shutdown('):]
shutdown = shutdown[:shutdown.index('\n}')]
assert shutdown.index('vfs_sync_all()') < shutdown.index('acpi_poweroff()')
assert '0x604' not in shutdown

with tempfile.TemporaryDirectory() as temporary:
    path = Path(temporary)
    (path / 'test.c').write_text(code)
    subprocess.run(['gcc', '-std=c11', '-Wall', '-Wextra', '-Werror', '-fsanitize=address,undefined',
                    '-fno-pie', '-no-pie', str(path / 'test.c'), '-o', str(path / 'test')], check=True)
    subprocess.run([str(path / 'test')], check=True)

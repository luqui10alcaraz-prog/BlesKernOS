#!/usr/bin/env python3
"""Exercise the production profile parser with a stubbed network and storage."""
from pathlib import Path
import subprocess
import tempfile

root = Path(__file__).resolve().parents[2]
source = (root / 'kernel/core/admin.c').read_text(encoding='utf-8')

def function(signature):
    start = source.index(signature)
    end = source.index('\n}', start) + 2
    return source[start:end]

code = r'''
#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#define kmemset memset
#define kstrncpy strncpy
static int config_lock;
static char saved[256];
static uint8_t applied_secondary[4];
static bool copy_string_from_user(char *dst, unsigned n, const char *src) {
    if (!src || strlen(src) >= n) return false;
    strcpy(dst, src); return true;
}
static bool network_dhcp(unsigned timeout) { return timeout == 5000; }
static bool network_configure(const uint8_t *a, const uint8_t *m,
                              const uint8_t *g, const uint8_t *d) {
    (void)a; (void)m; (void)g; (void)d; return true;
}
static bool network_set_secondary_dns(const uint8_t *address) {
    memcpy(applied_secondary,address,4); return true;
}
static void kmutex_lock(int *p) { (void)p; }
static void kmutex_unlock(int *p) { (void)p; }
static bool vfs_write_all(const char *path, const char *data, int n) {
    (void)path; assert(n >= 0 && n < (int)sizeof(saved));
    memcpy(saved, data, n); saved[n] = 0; return true;
}
static bool vfs_rename(const char *a, const char *b) { (void)a; (void)b; return true; }
static unsigned task_current_process_id(void) { return 1; }
static void admin_emit(int a, int b, const char *c, const char *d, unsigned e) {
    (void)a; (void)b; (void)c; (void)d; (void)e;
}
#define BK_EVENT_NETWORK 4
'''
code += function('static bool ipv4(') + '\n'
code += function('static bool network_profile_apply_core(') + '\n'
code += function('bool bk_network_profile_apply(') + '\n'
code += function('bool bk_network_profile_apply_v2(') + '\n'
code += r'''
int main(void) {
    assert(bk_network_profile_apply(0, true, "", "x", "10.", "999.1.1.1"));
    assert(strstr(saved, "dhcp=1\nip=0.0.0.0\nmask=0.0.0.0\n"));
    assert(!bk_network_profile_apply(0, false, "", "255.255.255.0", "0.0.0.0", "0.0.0.0"));
    assert(!bk_network_profile_apply(0, false, "10.0.0.2", "255.0.255.0", "0.0.0.0", "0.0.0.0"));
    assert(!bk_network_profile_apply(0, true, NULL, "", "", ""));
    assert(!bk_network_profile_apply_v2(0,false,"10.0.0.2","255.255.255.0","0.0.0.0","1.1.1.1","invalid"));
    assert(bk_network_profile_apply_v2(0,false,"10.0.0.2","255.255.255.0","0.0.0.0","1.1.1.1","9.9.9.9"));
    assert(applied_secondary[0]==9 && applied_secondary[3]==9 && strstr(saved,"dns2=9.9.9.9\n"));
    assert(bk_network_profile_apply_v2(0,true,"","","","","bad"));
    assert(strstr(saved,"dns2=0.0.0.0\n"));
    puts("PASS DHCP ignores invalid manual IPv4 fields and static validation remains enforced");
}
'''
with tempfile.TemporaryDirectory() as directory:
    path = Path(directory)
    (path / 'test.c').write_text(code, encoding='utf-8')
    subprocess.run(['gcc', '-std=c11', '-Wall', '-Wextra', '-Werror',
                    str(path / 'test.c'), '-o', str(path / 'test')], check=True)
    subprocess.run([str(path / 'test')], check=True)

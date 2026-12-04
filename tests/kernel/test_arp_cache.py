#!/usr/bin/env python3
"""Exercise the production ARP cache with interleaved replies."""
from pathlib import Path
import subprocess
import tempfile

root = Path(__file__).resolve().parents[2]
source = (root / 'kernel/drivers/network/netstack.c').read_text(encoding='utf-8')
def function(signature):
    start = source.index(signature)
    return source[start:source.index('\n}', start) + 2]

code = r'''
#include <stdint.h>
#include <stdbool.h>
#include <string.h>
#include <assert.h>
#include <stdio.h>
#define kmemcpy memcpy
#define kmemset memset
#define kmemcmp memcmp
#define ARP_CACHE_SIZE 8U
typedef struct { uint8_t ip[4],mac[6]; bool valid; uint32_t learned_tick; } arp_cache_entry_t;
static arp_cache_entry_t g_arp_cache[ARP_CACHE_SIZE];
static uint32_t g_arp_next;
static volatile uint32_t g_arp_lock;
static bool g_configured;
static uint8_t g_ip[4],g_mask[4];
static uint32_t ticks;
static uint32_t pit_get_ticks(void) { return ticks; }
static uint32_t pit_get_frequency_hz(void) { return 100U; }
static void net_spin_lock(volatile uint32_t *p) { while (__sync_lock_test_and_set(p,1U)) {} }
static void net_spin_unlock(volatile uint32_t *p) { __sync_lock_release(p); }
'''
for signature in ('static void arp_cache_clear(', 'static bool arp_cache_lookup(', 'static void arp_cache_learn(', 'static void arp_cache_touch(', 'static bool tcp_reset_wrong_local_mac('):
    code += function(signature) + '\n'
code += r'''
int main(void) {
 uint8_t a[4]={10,9,0,1}, b[4]={10,9,0,2}, zero[4]={0};
 uint8_t ma[6]={2,0,0,0,0,1}, mb[6]={2,0,0,0,0,2}, out[6];
 arp_cache_learn(a,ma); arp_cache_learn(b,mb);
 g_configured=true;g_ip[0]=10;g_ip[1]=9;g_mask[0]=255;g_mask[1]=255;g_mask[2]=255;
 assert(!tcp_reset_wrong_local_mac(a,ma));
 assert(tcp_reset_wrong_local_mac(a,mb));
 uint8_t remote[4]={8,8,8,8},unknown[4]={10,9,0,20};
 assert(!tcp_reset_wrong_local_mac(remote,mb) && !tcp_reset_wrong_local_mac(unknown,mb));
 g_configured=false;assert(!tcp_reset_wrong_local_mac(a,mb));g_configured=true;
 assert(arp_cache_lookup(a,out) && !memcmp(out,ma,6));
 assert(arp_cache_lookup(b,out) && !memcmp(out,mb,6));
 mb[5]=3;arp_cache_learn(b,mb);assert(arp_cache_lookup(b,out) && !memcmp(out,mb,6));
 arp_cache_learn(zero,ma);assert(!arp_cache_lookup(zero,out));
 ticks=5000;arp_cache_touch(a,mb);arp_cache_touch(b,mb);
 ticks=6000;assert(!arp_cache_lookup(a,out) && arp_cache_lookup(b,out));
 ticks=11000;assert(!arp_cache_lookup(b,out));
 arp_cache_learn(a,ma);
 arp_cache_clear();assert(!arp_cache_lookup(a,out) && !arp_cache_lookup(b,out));
 puts("PASS ARP concurrent destinations, update and configuration reset");
}
'''
with tempfile.TemporaryDirectory() as directory:
    path = Path(directory) / 'arp.c'
    path.write_text(code, encoding='utf-8')
    binary = path.with_suffix('')
    subprocess.run(['gcc','-std=c11','-Wall','-Wextra','-Werror', '-fsanitize=address,undefined',
                    '-fno-pie','-no-pie',str(path),'-o',str(binary)],check=True)
    subprocess.run([str(binary)],check=True)

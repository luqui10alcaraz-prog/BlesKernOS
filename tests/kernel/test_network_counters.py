#!/usr/bin/env python3
"""Run the production Ethernet accounting functions with a fake driver."""
from pathlib import Path
import subprocess
import tempfile

root=Path(__file__).resolve().parents[2]
src=(root/'kernel/net/network.c').read_text(encoding='utf-8')
def function(signature):
    start=src.index(signature)
    return src[start:src.index('\n}',start)+2]
code=r'''
#include <stdint.h>
#include <stdbool.h>
#include <assert.h>
#include <stdio.h>
#include "sdk/include/bleskernos_net_counters.h"
#define NET_FRAME_MAX 1536U
typedef struct { const char *name; const uint8_t *mac; uint16_t mtu;
 bool (*send)(const void *,uint16_t); bool (*link_up)(void); void (*poll)(void); } net_device_ops_t;
typedef void (*net_rx_handler_t)(const uint8_t *,uint16_t);
static const net_device_ops_t *g_device;
static net_rx_handler_t g_rx_handler;
static uint32_t g_rx_packets,g_tx_packets,g_rx_dropped,g_rx_bytes,g_tx_bytes,g_tx_failed;
'''
for signature in ('bool netdev_register(', 'bool netdev_send(',
                  'void netdev_receive(', 'void netdev_get_counters('):
    code+=function(signature)+'\n'
code+=r'''
static bool success=true;
static bool send_frame(const void *p,uint16_t n) { (void)p; (void)n; return success; }
static bool link(void) { return true; }
static void recv_frame(const uint8_t *p,uint16_t n) { (void)p; (void)n; }
int main(void) {
 uint8_t mac[6]={2,0,0,0,0,1}, frame[128]={0};
 net_device_ops_t dev={"test",mac,1500,send_frame,link,0}; bk_net_counters_t c;
 assert(netdev_register(&dev)); g_rx_handler=recv_frame;
 assert(netdev_send(frame,64)); success=false; assert(!netdev_send(frame,80));
 netdev_receive(frame,100); netdev_receive(frame,4); g_rx_handler=0; netdev_receive(frame,50);
 netdev_get_counters(&c);
 assert(c.tx_bytes==64 && c.tx_failed==1 && c.rx_bytes==150 && c.rx_dropped==2 && c.link_known);
 assert(g_rx_packets==2 && g_tx_packets==1);
 puts("PASS Ethernet counters: frame bytes, successful packets, failed sends, RX drops, known link");
}
'''
with tempfile.TemporaryDirectory() as directory:
    path=Path(directory)
    (path/'test.c').write_text(code,encoding='utf-8')
    subprocess.run(['gcc','-std=c11','-Wall','-Wextra','-Werror','-I',str(root),str(path/'test.c'),'-o',str(path/'test')],check=True)
    subprocess.run([str(path/'test')],check=True)

#!/usr/bin/env python3
"""Exercise the production UDP datagram queue, including wrap and overflow."""
from pathlib import Path
import subprocess
import tempfile

root=Path(__file__).resolve().parents[2]
src=(root/'kernel/drivers/network/netstack.c').read_text(encoding='utf-8')
types=src[src.index('#define UDP_HANDLE_BASE'):src.index('static tcp_socket_t g_sockets')]
def function(signature):
    start=src.index(signature)
    return src[start:src.index('\n}',start)+2]
code='''#include <stdint.h>\n#include <stdbool.h>\n#include <string.h>\n#include <assert.h>\n#include <stdio.h>\n#define kmemcpy memcpy\n'''
code+=types+function('static bool udp_queue_push(')+'\n'+function('static int32_t udp_queue_pop(')
code+=r'''
int main(void) {
 udp_socket_t s={0}; uint8_t src[4]={10,0,0,1}, from[4], out[16]; uint16_t port;
 for (int i=0;i<4;i++) { uint8_t x=(uint8_t)i; assert(udp_queue_push(&s,&x,1,src,(uint16_t)(100+i))); }
 uint8_t extra=9; assert(!udp_queue_push(&s,&extra,1,src,200));
 for (int i=0;i<2;i++) { assert(udp_queue_pop(&s,from,&port,out,sizeof(out))==1); assert(out[0]==i && port==100+i && !memcmp(src,from,4)); }
 assert(udp_queue_push(&s,&extra,1,src,200));
 assert(udp_queue_push(&s,(const uint8_t *)"abcdef",6,src,201));
 for (int i=2;i<4;i++) { assert(udp_queue_pop(&s,from,&port,out,sizeof(out))==1); assert(out[0]==i); }
 assert(udp_queue_pop(&s,from,&port,out,sizeof(out))==1 && out[0]==9);
 assert(udp_queue_pop(&s,from,&port,out,3)==3 && !memcmp(out,"abc",3) && port==201);
 assert(udp_queue_pop(&s,from,&port,out,sizeof(out))==-1);
 assert(udp_queue_push(&s,&extra,0,src,202));
 assert(udp_queue_pop(&s,from,&port,out,sizeof(out))==0 && port==202 && !s.receive_count);
 puts("PASS UDP queue ordering, overflow, wrap, truncation and empty datagrams");
}
'''
with tempfile.TemporaryDirectory() as directory:
    path=Path(directory)
    (path/'test.c').write_text(code,encoding='utf-8')
    subprocess.run(['gcc','-std=c11','-Wall','-Wextra','-Werror','-fsanitize=address,undefined',str(path/'test.c'),'-o',str(path/'test')],check=True)
    subprocess.run([str(path/'test')],check=True)

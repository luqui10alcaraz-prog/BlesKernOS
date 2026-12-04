#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "sdk/include/bleskernos_lan_protocol.h"

int main(void) {
    bk_lan_identity_t a = {{2,1,2,3,4,5},{192,168,1,4},0,"PC-A","WORKGROUP","Equipo A","BlesKernOS 0.10"};
    bk_lan_identity_t decoded;
    bk_lan_table_t table = {0};
    uint8_t local[4]={192,168,1,3}, mask[4]={255,255,255,0};
    uint8_t bytes[BK_LAN_PACKET_MAX], type;
    assert(!bk_lan_encode(bytes, sizeof(bytes), BK_LAN_QUERY, NULL));
    assert(bk_lan_string_valid("Descripci\xc3\xb3n",12,true));
    assert(!bk_lan_string_valid("\xc0\x80",2,true));
    assert(!bk_lan_string_valid("\xed\xa0\x80",3,true));
    assert(!bk_lan_string_valid("abc\n",4,true));
    uint32_t n=bk_lan_encode(bytes,sizeof(bytes),BK_LAN_ANNOUNCE,&a);
    assert(n>26);
    assert(bk_lan_decode(bytes,n,a.ip,local,mask,&decoded,&type));
    assert(type==BK_LAN_ANNOUNCE && !strcmp(decoded.name,"PC-A"));
    assert(!strcmp(decoded.group,"WORKGROUP") && decoded.services==0);
    for (uint32_t i=0;i<n;i++) assert(!bk_lan_decode(bytes,i,a.ip,local,mask,&decoded,&type));
    uint8_t foreign[4]={10,0,0,4};
    assert(!bk_lan_decode(bytes,n,foreign,local,mask,&decoded,&type));
    uint8_t noncontiguous[4]={255,0,255,0};
    assert(!bk_lan_decode(bytes,n,a.ip,local,noncontiguous,&decoded,&type));
    uint8_t broadcast[4]={192,168,1,255};
    bytes[17]=255;
    assert(!bk_lan_decode(bytes,n,broadcast,local,mask,&decoded,&type));
    bytes[17]=4;
    bytes[4]=2; assert(!bk_lan_decode(bytes,n,a.ip,local,mask,&decoded,&type)); bytes[4]=1;
    bytes[26]=0; assert(!bk_lan_decode(bytes,n,a.ip,local,mask,&decoded,&type)); bytes[26]='P';
    assert(bk_lan_decode(bytes,n,a.ip,local,mask,&decoded,&type));
    assert(bk_lan_update(&table,&decoded,100));
    decoded.ip[3]=8; strcpy(decoded.name,"PC-B");
    assert(bk_lan_update(&table,&decoded,500));
    assert(table.peers[0].identity.ip[3]==8 && !table.peers[1].used);
    bk_lan_expire(&table,90499); assert(table.peers[0].used);
    bk_lan_expire(&table,90500); assert(!table.peers[0].used);
    assert(bk_lan_update(&table,&decoded,UINT32_MAX-1000U));
    bk_lan_expire(&table,100); assert(table.peers[0].used);
    bk_lan_expire(&table,90000); assert(!table.peers[0].used);
    uint32_t random=0x12345678U;
    for (uint32_t round=0;round<10000;round++) {
        uint8_t fuzz[BK_LAN_PACKET_MAX];
        for (uint32_t i=0;i<sizeof(fuzz);i++) { random=random*1664525U+1013904223U; fuzz[i]=(uint8_t)(random>>24); }
        uint32_t length=round%(BK_LAN_PACKET_MAX+1U);
        (void)bk_lan_decode(fuzz,length,a.ip,local,mask,&decoded,&type);
    }
    puts("LAN protocol: PASS");
    return 0;
}

#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "sdk/include/bleskernos_lan_shares.h"
int main(void) {
    bk_lan_shares_t a={0},b={0};uint8_t bytes[BK_LAN_SHARES_DATA_MAX],mutated[BK_LAN_SHARES_DATA_MAX];
    a.enabled=true;a.count=1;
    strcpy(a.entries[0].name,"Publico");strcpy(a.entries[0].root,"/TEMP/Publico");
    strcpy(a.entries[0].description,"Documentos");a.entries[0].flags=BK_LAN_SHARE_GUEST;
    uint32_t n=bk_lan_shares_encode(bytes,sizeof(bytes),&a);
    assert(n && bk_lan_shares_decode(bytes,n,&b));
    assert(b.enabled && b.count==1 && !strcmp(b.entries[0].root,"/TEMP/Publico"));
    for(uint32_t i=0;i<n;i++) {
        b.enabled=true;b.count=1;
        assert(!bk_lan_shares_decode(bytes,i,&b));assert(!b.enabled && !b.count);
    }
    memcpy(mutated,bytes,n);mutated[13]=0;
    assert(!bk_lan_shares_decode(mutated,n,&b) && !b.enabled);
    memcpy(mutated,bytes,n);mutated[8]=0x80;
    assert(!bk_lan_shares_decode(mutated,n,&b));
    a.count=2;a.entries[1]=a.entries[0];strcpy(a.entries[1].name,"PUBLICO");
    assert(!bk_lan_shares_encode(bytes,sizeof(bytes),&a));
    a.count=1;strcpy(a.entries[0].root,"/TEMP/../SYSTEM");
    assert(!bk_lan_shares_encode(bytes,sizeof(bytes),&a));
    strcpy(a.entries[0].root,"/");assert(!bk_lan_shares_encode(bytes,sizeof(bytes),&a));
    puts("LAN shares registry: PASS");
}

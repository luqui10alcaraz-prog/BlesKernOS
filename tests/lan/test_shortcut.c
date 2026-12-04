#include <assert.h>
#include <string.h>
#include <stdio.h>
#include "sdk/include/bleskernos_lan_shortcut.h"
int main(void) {
    bk_lan_shortcut_t a={{10,9,0,10},"NODE-0","Public","docs/report"},b={0};
    uint8_t data[BK_LAN_SHORTCUT_MAX];
    uint32_t n=bk_lan_shortcut_encode(data,sizeof(data),&a);
    assert(n && bk_lan_shortcut_decode(data,n,&b));
    assert(!memcmp(a.address,b.address,4) && !strcmp(a.host,b.host) &&
           !strcmp(a.share,b.share) && !strcmp(a.path,b.path));
    for(uint32_t i=0;i<n;i++)assert(!bk_lan_shortcut_decode(data,i,&b));
    data[4]=2;assert(!bk_lan_shortcut_decode(data,n,&b));data[4]=1;
    data[14]=0;assert(!bk_lan_shortcut_decode(data,n,&b));data[14]='N';
    strcpy(a.path,"../private");assert(!bk_lan_shortcut_encode(data,sizeof(data),&a));
    a.path[0]=0;a.share[0]=0;n=bk_lan_shortcut_encode(data,sizeof(data),&a);
    assert(n && bk_lan_shortcut_decode(data,n,&b) && !b.share[0]);
    a.address[0]=127;assert(!bk_lan_shortcut_encode(data,sizeof(data),&a));
    puts("LAN shortcut: PASS");
}

#include <assert.h>
#include <string.h>
#include "bleskernos_lan_client.h"

int main(void) {
    bk_lan_snapshot_t s={0};
    s.count=1;
    s.peers[0].mac[0]=2;s.peers[0].mac[5]=1;s.peers[0].ip[0]=10;s.peers[0].ip[3]=1;
    strcpy(s.peers[0].name,"PC-A");strcpy(s.peers[0].group,"WORKGROUP");
    strcpy(s.peers[0].os,"BlesKernOS 0.10");
    assert(bk_lan_snapshot_contents_valid(&s));
    memset(s.peers[0].name,'A',sizeof(s.peers[0].name));
    assert(!bk_lan_snapshot_contents_valid(&s));
    strcpy(s.peers[0].name,"PC-A");s.peers[0].description[0]='\n';
    assert(!bk_lan_snapshot_contents_valid(&s));
    s.peers[0].description[0]=0;s.count=BK_LAN_PEERS_MAX+1;
    assert(!bk_lan_snapshot_contents_valid(&s));
    return 0;
}

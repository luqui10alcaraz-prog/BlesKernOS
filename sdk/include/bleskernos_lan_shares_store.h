/* Bounded local persistence for explicitly configured LAN shares. */
#ifndef BLESKERNOS_LAN_SHARES_STORE_H
#define BLESKERNOS_LAN_SHARES_STORE_H
#include <stdio.h>
#include "bleskernos_api.h"
#include "bleskernos_lan_shares.h"

/* Missing, truncated and invalid registries all fail closed. The caller may
 * present an empty configuration to the user after handling the error. */
static inline bool bk_lan_shares_load(bk_lan_shares_t *shares) {
    if(!shares)return false;
    shares->enabled=false;shares->count=0;
    int fd=bk_file_open(BK_LAN_SHARES_CONFIG,BK_FILE_READ_ONLY);
    if(fd<0)return false;
    int32_t length=bk_file_size(fd);bool ok=false;
    if(length>=8 && length<=(int32_t)BK_LAN_SHARES_DATA_MAX) {
        uint8_t *data=bk_sys_alloc((uint32_t)length);
        if(data) {
            uint32_t used=0;
            while(used<(uint32_t)length) {
                int n=bk_file_read(fd,data+used,(uint32_t)length-used);
                if(n<=0 || (uint32_t)n>(uint32_t)length-used)break;
                used+=(uint32_t)n;
            }
            ok=used==(uint32_t)length && bk_lan_shares_decode(data,used,shares);
            bk_sys_free(data);
        }
    }
    if(!bk_file_close(fd))ok=false;
    if(!ok){shares->enabled=false;shares->count=0;}
    return ok;
}
static inline bool bk_lan_shares_save(const bk_lan_shares_t *shares) {
    if(!shares)return false;
    uint8_t *data=bk_sys_alloc(BK_LAN_SHARES_DATA_MAX);
    if(!data)return false;
    uint32_t size=bk_lan_shares_encode(data,BK_LAN_SHARES_DATA_MAX,shares);
    char temporary[96];
    int chars=snprintf(temporary,sizeof(temporary),"/SYSTEM/USER/CONFIG/SHARES-%u.NEW",bk_sys_getpid());
    bool ok=size && chars>0 && (uint32_t)chars<sizeof(temporary) && bk_file_write_all(temporary,data,size);
    bk_sys_free(data);
    if(ok)ok=bk_file_rename(temporary,BK_LAN_SHARES_CONFIG);
    if(!ok && chars>0 && (uint32_t)chars<sizeof(temporary))(void)bk_file_remove(temporary);
    return ok;
}
#endif

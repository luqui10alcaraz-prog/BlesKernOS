/* Validated request paths for BKFS. Authorization and VFS confinement are
 * separate checks and must still happen on the server. */
#ifndef BLESKERNOS_LAN_FILES_OPS_H
#define BLESKERNOS_LAN_FILES_OPS_H
#include "bleskernos_lan_files_protocol.h"
#include "bleskernos_lan_protocol.h"

#define BK_LAN_FILES_SHARE_NAME_MAX 31U
#define BK_LAN_FILES_PATH_MAX 255U

typedef struct {
    char share[BK_LAN_FILES_SHARE_NAME_MAX+1U];
    char path[BK_LAN_FILES_PATH_MAX+1U];
} bk_lan_files_path_t;

/* Body prefix: one-byte share length, two-byte big-endian relative-path
 * length, UTF-8 share name, UTF-8 relative path. Empty path means the root.
 * On success consumed points to the first operation-specific byte. */
static inline bool bk_lan_files_parse_path(const uint8_t *body,uint32_t size,
                                          bk_lan_files_path_t *out,uint32_t *consumed) {
    if(!body || !out || !consumed || size<3U)return false;
    uint32_t share=body[0],path=((uint32_t)body[1]<<8)|body[2];
    if(!share || share>BK_LAN_FILES_SHARE_NAME_MAX || path>BK_LAN_FILES_PATH_MAX ||
       share+path>size-3U || !bk_lan_string_valid((const char *)body+3,share,true) ||
       !bk_lan_string_valid((const char *)body+3+share,path,false))return false;
    for(uint32_t i=0;i<share;i++) {
        uint8_t c=body[3+i];
        if(c=='/' || c=='\\' || c==':')return false;
    }
    if((share==1 && body[3]=='.') ||
       (share==2 && body[3]=='.' && body[4]=='.'))return false;
    uint32_t component=0;
    for(uint32_t i=0;i<path;i++) {
        uint8_t c=body[3+share+i];
        if(c=='\\' || c==':')return false;
        if(c=='/') {
            if(!component || (component==1 && body[3+share+i-1]=='.') ||
               (component==2 && body[3+share+i-1]=='.' && body[3+share+i-2]=='.'))return false;
            component=0;
        } else component++;
    }
    if(path && (!component || (component==1 && body[3+share+path-1]=='.') ||
       (component==2 && body[3+share+path-1]=='.' && body[3+share+path-2]=='.')))return false;
    for(uint32_t i=0;i<share;i++)out->share[i]=(char)body[3+i];
    out->share[share]=0;
    for(uint32_t i=0;i<path;i++)out->path[i]=(char)body[3+share+i];
    out->path[path]=0;*consumed=3U+share+path;
    return true;
}
#endif

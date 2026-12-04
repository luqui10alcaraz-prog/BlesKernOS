/* Versioned desktop shortcuts carry no credentials or authority. */
#ifndef BLESKERNOS_LAN_SHORTCUT_H
#define BLESKERNOS_LAN_SHORTCUT_H
#include "bleskernos_lan_files_ops.h"
#define BK_LAN_SHORTCUT_MAX 340U
typedef struct {
    uint8_t address[4];
    char host[32],share[32],path[256];
} bk_lan_shortcut_t;
static inline bool bk_lan_shortcut_valid(const bk_lan_shortcut_t *link) {
    if(!link || !link->address[0] || link->address[0]==127U || link->address[0]>=224U)return false;
    uint32_t host=bk_lan_string_length(link->host,sizeof(link->host));
    uint32_t share=bk_lan_string_length(link->share,sizeof(link->share));
    uint32_t path=bk_lan_string_length(link->path,sizeof(link->path));
    if(!host || host==sizeof(link->host) || share==sizeof(link->share) || path==sizeof(link->path) ||
       !bk_lan_string_valid(link->host,host,true) || (!share && path))return false;
    if(share) {
        uint8_t body[3U+BK_LAN_FILES_SHARE_NAME_MAX+BK_LAN_FILES_PATH_MAX];
        body[0]=(uint8_t)share;body[1]=(uint8_t)(path>>8);body[2]=(uint8_t)path;
        for(uint32_t i=0;i<share;i++)body[3+i]=(uint8_t)link->share[i];
        for(uint32_t i=0;i<path;i++)body[3+share+i]=(uint8_t)link->path[i];
        bk_lan_files_path_t parsed;uint32_t used;
        if(!bk_lan_files_parse_path(body,3U+share+path,&parsed,&used))return false;
    }
    return true;
}
static inline uint32_t bk_lan_shortcut_encode(uint8_t *out,uint32_t capacity,const bk_lan_shortcut_t *link) {
    if(!out || !bk_lan_shortcut_valid(link))return 0;
    uint32_t a=bk_lan_string_length(link->host,sizeof(link->host));
    uint32_t b=bk_lan_string_length(link->share,sizeof(link->share));
    uint32_t c=bk_lan_string_length(link->path,sizeof(link->path));
    uint32_t total=14U+a+b+c;if(total>capacity || total>BK_LAN_SHORTCUT_MAX)return 0;
    out[0]='B';out[1]='K';out[2]='L';out[3]='S';out[4]=1;out[5]=0;
    for(uint32_t i=0;i<4;i++)out[6+i]=link->address[i];
    out[10]=(uint8_t)a;out[11]=(uint8_t)b;out[12]=(uint8_t)(c>>8);out[13]=(uint8_t)c;
    uint32_t p=14;for(uint32_t i=0;i<a;i++)out[p++]=(uint8_t)link->host[i];
    for(uint32_t i=0;i<b;i++)out[p++]=(uint8_t)link->share[i];
    for(uint32_t i=0;i<c;i++)out[p++]=(uint8_t)link->path[i];
    return p;
}
static inline bool bk_lan_shortcut_decode(const uint8_t *data,uint32_t size,bk_lan_shortcut_t *link) {
    if(!data || !link || size<14U || size>BK_LAN_SHORTCUT_MAX ||
       data[0]!='B' || data[1]!='K' || data[2]!='L' || data[3]!='S' || data[4]!=1 || data[5])return false;
    uint32_t a=data[10],b=data[11],c=((uint32_t)data[12]<<8)|data[13];
    if(!a || a>=sizeof(link->host) || b>=sizeof(link->share) || c>=sizeof(link->path) ||
       a+b+c!=size-14U || !bk_lan_string_valid((const char *)data+14,a,true) ||
       !bk_lan_string_valid((const char *)data+14+a,b,false) ||
       !bk_lan_string_valid((const char *)data+14+a+b,c,false))return false;
    for(uint32_t i=0;i<4;i++)link->address[i]=data[6+i];
    uint32_t p=14;for(uint32_t i=0;i<a;i++)link->host[i]=(char)data[p++];
    link->host[a]=0;
    for(uint32_t i=0;i<b;i++)link->share[i]=(char)data[p++];
    link->share[b]=0;
    for(uint32_t i=0;i<c;i++)link->path[i]=(char)data[p++];
    link->path[c]=0;
    return bk_lan_shortcut_valid(link);
}
#endif

/* Persistent, bounded share registry. This file only validates metadata;
 * the service must authorize each request and validate canonical roots. */
#ifndef BLESKERNOS_LAN_SHARES_H
#define BLESKERNOS_LAN_SHARES_H
#include "bleskernos_lan_files_ops.h"

#define BK_LAN_SHARES_CONFIG "/SYSTEM/USER/CONFIG/SHARES.DAT"
#define BK_LAN_SHARES_MAX 8U
#define BK_LAN_SHARES_DATA_MAX 3072U
#define BK_LAN_SHARE_GUEST 1U
#define BK_LAN_SHARE_WRITE 2U

typedef struct {
    char name[32],root[256],description[64];
    uint8_t flags;
} bk_lan_share_t;
typedef struct {
    bool enabled;
    uint8_t count;
    bk_lan_share_t entries[BK_LAN_SHARES_MAX];
} bk_lan_shares_t;

static inline bool bk_lan_share_name_equal(const char *a,const char *b) {
    while(*a && *b) {
        uint8_t x=(uint8_t)*a++,y=(uint8_t)*b++;
        if(x>='A' && x<='Z')x+=(uint8_t)('a'-'A');
        if(y>='A' && y<='Z')y+=(uint8_t)('a'-'A');
        if(x!=y)return false;
    }
    return !*a && !*b;
}
static inline bool bk_lan_share_valid(const bk_lan_share_t *s) {
    if(!s || (s->flags & ~(BK_LAN_SHARE_GUEST|BK_LAN_SHARE_WRITE)))return false;
    uint32_t n=bk_lan_string_length(s->name,sizeof(s->name));
    uint32_t r=bk_lan_string_length(s->root,sizeof(s->root));
    uint32_t d=bk_lan_string_length(s->description,sizeof(s->description));
    if(!n || n==sizeof(s->name) || r<2 || r==sizeof(s->root) ||
       d==sizeof(s->description) || s->root[0]!='/' ||
       !bk_lan_string_valid(s->name,n,true) || !bk_lan_string_valid(s->root,r,true) ||
       !bk_lan_string_valid(s->description,d,false))return false;
    for(uint32_t i=0;i<n;i++)if(s->name[i]=='/' || s->name[i]=='\\' || s->name[i]==':')return false;
    if((n==1 && s->name[0]=='.') || (n==2 && s->name[0]=='.' && s->name[1]=='.'))return false;
    uint32_t component=0;
    for(uint32_t i=1;i<r;i++) {
        char c=s->root[i];
        if(c=='\\' || c==':')return false;
        if(c=='/') {
            if(!component || (component==1 && s->root[i-1]=='.') ||
               (component==2 && s->root[i-1]=='.' && s->root[i-2]=='.'))return false;
            component=0;
        } else component++;
    }
    return component && !(component==1 && s->root[r-1]=='.') &&
        !(component==2 && s->root[r-1]=='.' && s->root[r-2]=='.');
}
/* Decode the entire registry or fail closed. No struct layout is persisted. */
static inline bool bk_lan_shares_decode(const uint8_t *data,uint32_t size,bk_lan_shares_t *out) {
    if(!out)return false;
    out->enabled=false;out->count=0;
    if(!data || size<8U || size>BK_LAN_SHARES_DATA_MAX ||
       data[0]!='B' || data[1]!='K' || data[2]!='S' || data[3]!='C' ||
       data[4]!=1 || data[5]>1 || data[6]>BK_LAN_SHARES_MAX || data[7])return false;
    uint32_t pos=8,count=data[6];
    for(uint32_t i=0;i<count;i++) {
        if(size-pos<5U)return false;
        uint8_t flags=data[pos++],n=data[pos++];
        uint32_t root=((uint32_t)data[pos]<<8)|data[pos+1];pos+=2;
        uint32_t desc=data[pos++];
        if(!n || n>=sizeof(out->entries[i].name) || root>=sizeof(out->entries[i].root) ||
           desc>=sizeof(out->entries[i].description) || n+root+desc>size-pos ||
           !bk_lan_string_valid((const char *)data+pos,n,true) ||
           !bk_lan_string_valid((const char *)data+pos+n,root,true) ||
           !bk_lan_string_valid((const char *)data+pos+n+root,desc,false))return false;
        bk_lan_share_t *s=&out->entries[i];s->flags=flags;
        for(uint32_t j=0;j<n;j++)s->name[j]=(char)data[pos++];
        s->name[n]=0;
        for(uint32_t j=0;j<root;j++)s->root[j]=(char)data[pos++];
        s->root[root]=0;
        for(uint32_t j=0;j<desc;j++)s->description[j]=(char)data[pos++];
        s->description[desc]=0;
        if(!bk_lan_share_valid(s))return false;
        for(uint32_t j=0;j<i;j++)if(bk_lan_share_name_equal(out->entries[j].name,s->name))return false;
    }
    if(pos!=size)return false;
    out->count=(uint8_t)count;out->enabled=data[5]!=0;return true;
}
static inline uint32_t bk_lan_shares_encode(uint8_t *out,uint32_t capacity,const bk_lan_shares_t *shares) {
    if(!out || !shares || shares->count>BK_LAN_SHARES_MAX || capacity<8U)return 0;
    uint32_t pos=8;
    for(uint32_t i=0;i<shares->count;i++) {
        const bk_lan_share_t *s=&shares->entries[i];
        if(!bk_lan_share_valid(s))return 0;
        for(uint32_t j=0;j<i;j++)if(bk_lan_share_name_equal(shares->entries[j].name,s->name))return 0;
        uint32_t n=bk_lan_string_length(s->name,sizeof(s->name));
        uint32_t r=bk_lan_string_length(s->root,sizeof(s->root));
        uint32_t d=bk_lan_string_length(s->description,sizeof(s->description));
        if(pos+5U+n+r+d>capacity || pos+5U+n+r+d>BK_LAN_SHARES_DATA_MAX)return 0;
        out[pos++]=s->flags;out[pos++]=(uint8_t)n;out[pos++]=(uint8_t)(r>>8);out[pos++]=(uint8_t)r;out[pos++]=(uint8_t)d;
        for(uint32_t j=0;j<n;j++)out[pos++]=(uint8_t)s->name[j];
        for(uint32_t j=0;j<r;j++)out[pos++]=(uint8_t)s->root[j];
        for(uint32_t j=0;j<d;j++)out[pos++]=(uint8_t)s->description[j];
    }
    out[0]='B';out[1]='K';out[2]='S';out[3]='C';out[4]=1;out[5]=shares->enabled?1:0;
    out[6]=shares->count;out[7]=0;return pos;
}
#endif

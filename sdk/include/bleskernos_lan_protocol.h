/* BlesKernOS LAN discovery wire protocol, version 1.
 * No credentials or resource paths are carried by discovery messages. */
#ifndef BLESKERNOS_LAN_PROTOCOL_H
#define BLESKERNOS_LAN_PROTOCOL_H

#include <stdint.h>
#include <stdbool.h>

#define BK_LAN_PORT 37291U
#define BK_LAN_PACKET_MAX 256U
#define BK_LAN_PEERS_MAX 24U
#define BK_LAN_EXPIRE_MS 90000U
#define BK_LAN_ANNOUNCE_MS 30000U
#define BK_LAN_QUERY 1U
#define BK_LAN_ANNOUNCE 2U
#define BK_LAN_PROTOCOL_MAJOR 1U
#define BK_LAN_PROTOCOL_MINOR 0U

typedef struct {
    uint8_t mac[6], ip[4];
    uint32_t services;
    char name[32], group[32], description[64], os[32];
} bk_lan_identity_t;

typedef struct {
    bk_lan_identity_t identity;
    uint32_t seen_ms;
    bool used;
} bk_lan_peer_t;

typedef struct { bk_lan_peer_t peers[BK_LAN_PEERS_MAX]; } bk_lan_table_t;

/* The fields are octet encoded. This avoids alignment and host byte order
 * dependencies on older hardware. Text is validated UTF-8 on the wire. */
static inline uint32_t bk_lan_string_length(const char *s, uint32_t capacity) {
    uint32_t n = 0;
    while (n < capacity && s[n]) n++;
    return n;
}
static inline bool bk_lan_string_valid(const char *s, uint32_t n, bool required) {
    if (required && !n) return false;
    for (uint32_t i=0;i<n;) {
        uint8_t c=(uint8_t)s[i++];
        if (c<0x80U) { if (c<32U || c==127U) return false; continue; }
        uint32_t count, value, minimum;
        if (c>=0xC2U && c<=0xDFU) { count=1; value=c&0x1FU; minimum=0x80U; }
        else if (c>=0xE0U && c<=0xEFU) { count=2; value=c&0x0FU; minimum=0x800U; }
        else if (c>=0xF0U && c<=0xF4U) { count=3; value=c&0x07U; minimum=0x10000U; }
        else return false;
        if (count>n-i) return false;
        for (uint32_t j=0;j<count;j++) {
            uint8_t next=(uint8_t)s[i++];
            if ((next&0xC0U)!=0x80U) return false;
            value=(value<<6)|(next&0x3FU);
        }
        if (value<minimum || value>0x10FFFFU || (value>=0xD800U && value<=0xDFFFU) ||
            (value>=0x80U && value<=0x9FU)) return false;
    }
    return true;
}
static inline bool bk_lan_mac_valid(const uint8_t *mac) {
    uint8_t any = 0;
    for (uint32_t i = 0; i < 6; i++) any |= mac[i];
    return any && !(mac[0] & 1U);
}
static inline uint32_t bk_lan_encode(uint8_t *out, uint32_t capacity,
                                     uint8_t type, const bk_lan_identity_t *id) {
    if (!out || !id) return 0;
    const char *strings[4] = {id->name, id->group, id->description, id->os};
    const uint32_t limits[4] = {sizeof(id->name), sizeof(id->group),
                                sizeof(id->description), sizeof(id->os)};
    uint32_t lengths[4], total = 26;
    if ((type != BK_LAN_QUERY && type != BK_LAN_ANNOUNCE) ||
        !bk_lan_mac_valid(id->mac)) return 0;
    for (uint32_t i = 0; i < 4; i++) {
        lengths[i] = bk_lan_string_length(strings[i], limits[i]);
        if (lengths[i] == limits[i] ||
            !bk_lan_string_valid(strings[i], lengths[i], i != 2)) return 0;
        total += lengths[i];
    }
    if (capacity < total || total > BK_LAN_PACKET_MAX) return 0;
    out[0]='B'; out[1]='K'; out[2]='L'; out[3]='N';
    out[4]=BK_LAN_PROTOCOL_MAJOR; out[5]=BK_LAN_PROTOCOL_MINOR;
    out[6]=type; out[7]=0;
    for (uint32_t i=0; i<6; i++) out[8+i]=id->mac[i];
    for (uint32_t i=0; i<4; i++) out[14+i]=id->ip[i];
    for (uint32_t i=0; i<4; i++) out[18+i]=(uint8_t)(id->services >> (24U-i*8U));
    for (uint32_t i=0; i<4; i++) out[22+i]=(uint8_t)lengths[i];
    uint32_t pos=26;
    for (uint32_t i=0; i<4; i++)
        for (uint32_t j=0; j<lengths[i]; j++) out[pos++]=(uint8_t)strings[i][j];
    return total;
}

/* Verify the sender against the active subnet and never trust its claimed IP.
 * No route to a remote network is used for discovery responses. */
static inline bool bk_lan_decode(const uint8_t *data, uint32_t length,
                                 const uint8_t source[4], const uint8_t local[4],
                                 const uint8_t mask[4], bk_lan_identity_t *id,
                                 uint8_t *type) {
    if (!data || !source || !local || !mask || !id || !type || length < 26 ||
        length > BK_LAN_PACKET_MAX || data[0]!='B' || data[1]!='K' ||
        data[2]!='L' || data[3]!='N' || data[4]!=BK_LAN_PROTOCOL_MAJOR ||
        data[7] || (data[6]!=BK_LAN_QUERY && data[6]!=BK_LAN_ANNOUNCE) ||
        !bk_lan_mac_valid(data+8)) return false;
    bool nonzero=false, different=false, mask_nonzero=false;
    uint32_t address_word=0, mask_word=0;
    for (uint32_t i=0; i<4; i++) {
        if (data[14+i]!=source[i] || (source[i]&mask[i])!=(local[i]&mask[i])) return false;
        nonzero |= source[i]!=0; different |= source[i]!=local[i]; mask_nonzero |= mask[i]!=0;
        address_word=(address_word<<8)|source[i]; mask_word=(mask_word<<8)|mask[i];
    }
    uint32_t host_mask=~mask_word, host=address_word&host_mask;
    if (!nonzero || !different || !mask_nonzero || source[0]==0 || source[0]>=224 || source[0]==127)
        return false;
    if ((host_mask & (host_mask+1U)) || (host_mask>1U && (!host || host==host_mask))) return false;
    char *strings[4] = {id->name, id->group, id->description, id->os};
    const uint32_t limits[4] = {sizeof(id->name), sizeof(id->group),
                                sizeof(id->description), sizeof(id->os)};
    uint32_t pos=26;
    for (uint32_t i=0; i<4; i++) {
        uint32_t n=data[22+i];
        if (n>=limits[i] || n>length-pos || !bk_lan_string_valid((const char *)data+pos,n,i!=2))
            return false;
        for (uint32_t j=0; j<n; j++) strings[i][j]=(char)data[pos++];
        strings[i][n]=0;
    }
    if (pos!=length) return false;
    for (uint32_t i=0; i<6; i++) id->mac[i]=data[8+i];
    for (uint32_t i=0; i<4; i++) id->ip[i]=source[i];
    id->services=((uint32_t)data[18]<<24)|((uint32_t)data[19]<<16)|
                 ((uint32_t)data[20]<<8)|data[21];
    *type=data[6];
    return true;
}

static inline void bk_lan_expire(bk_lan_table_t *table, uint32_t now) {
    for (uint32_t i=0; i<BK_LAN_PEERS_MAX; i++)
        if (table->peers[i].used && (uint32_t)(now-table->peers[i].seen_ms)>=BK_LAN_EXPIRE_MS)
            table->peers[i].used=false;
}
static inline bool bk_lan_update(bk_lan_table_t *table, const bk_lan_identity_t *identity,
                                 uint32_t now) {
    uint32_t free_slot=BK_LAN_PEERS_MAX;
    bk_lan_expire(table, now);
    for (uint32_t i=0; i<BK_LAN_PEERS_MAX; i++) {
        if (!table->peers[i].used) { if (free_slot==BK_LAN_PEERS_MAX) free_slot=i; continue; }
        bool same=true;
        for (uint32_t j=0; j<6; j++) if (table->peers[i].identity.mac[j]!=identity->mac[j]) same=false;
        if (same) { free_slot=i; break; }
    }
    if (free_slot==BK_LAN_PEERS_MAX) return false;
    table->peers[free_slot].identity=*identity;
    table->peers[free_slot].seen_ms=now;
    table->peers[free_slot].used=true;
    return true;
}
#endif

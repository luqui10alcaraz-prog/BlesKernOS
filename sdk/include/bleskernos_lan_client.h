/* Reusable user-space access to the local LAN discovery service. */
#ifndef BLESKERNOS_LAN_CLIENT_H
#define BLESKERNOS_LAN_CLIENT_H
#include <stdio.h>
#include "bleskernos_api.h"
#include "bleskernos_admin.h"
#include "bleskernos_lan.h"

static inline bool bk_lan_service_running(uint32_t *pid) {
    bk_startup_info_t entry;
    static const char path[]="/SYSTEM/SERVICES/LAND.BEX";
    for (uint32_t i=0;i<bk_startup_count();i++) {
        if (!bk_startup_get(i,&entry)) continue;
        uint32_t j=0; while (path[j] && entry.path[j]==path[j]) j++;
        if (!path[j] && !entry.path[j] && entry.state==BK_SERVICE_RUNNING && entry.pid) {
            if (pid) *pid=entry.pid;
            return true;
        }
    }
    return false;
}
static inline bool bk_lan_snapshot_text_valid(const char *text,uint32_t capacity,bool required) {
    uint32_t length=bk_lan_string_length(text,capacity);
    return length<capacity && bk_lan_string_valid(text,length,required);
}
static inline bool bk_lan_snapshot_contents_valid(const bk_lan_snapshot_t *snapshot) {
    if (!snapshot || snapshot->count>BK_LAN_PEERS_MAX) return false;
    for (uint32_t i=0;i<snapshot->count;i++) {
        const bk_lan_identity_t *peer=&snapshot->peers[i];
        if (!bk_lan_mac_valid(peer->mac) || !peer->ip[0] || peer->ip[0]==127U || peer->ip[0]>=224U ||
            !bk_lan_snapshot_text_valid(peer->name,sizeof(peer->name),true) ||
            !bk_lan_snapshot_text_valid(peer->group,sizeof(peer->group),true) ||
            !bk_lan_snapshot_text_valid(peer->description,sizeof(peer->description),false) ||
            !bk_lan_snapshot_text_valid(peer->os,sizeof(peer->os),true)) return false;
    }
    return true;
}
static inline bool bk_lan_snapshot_read(bk_lan_snapshot_t *out) {
    void *raw=0; uint32_t size=0, pid=0;
    if (!out || !bk_lan_service_running(&pid) ||
        !bk_file_read_all(BK_LAN_SNAPSHOT_PATH,&raw,&size) || !raw) return false;
    bool valid=false;
    if (size==sizeof(*out)) {
        const bk_lan_snapshot_t *s=raw;
        if (s->version==BK_LAN_SNAPSHOT_VERSION && s->size==size &&
            s->publisher_pid==pid && bk_lan_snapshot_contents_valid(s)) {
            *out=*s; valid=true;
        }
    }
    bk_sys_free(raw); return valid;
}
/* nonce must change for each request from the same process. Success confirms
 * only that the local request was written, not remote delivery. */
static inline bool bk_lan_request_discovery(const uint8_t address[4], uint32_t nonce) {
    bk_lan_request_t request={0}; char temporary[64];
    if (!bk_lan_service_running(0)) return false;
    request.version=BK_LAN_REQUEST_VERSION; request.size=sizeof(request);
    request.client_pid=bk_sys_getpid(); request.nonce=nonce;
    if (address) for (uint32_t i=0;i<4;i++) request.address[i]=address[i];
    int n=snprintf(temporary,sizeof(temporary),"/TEMP/LAN-%u.NEW",request.client_pid);
    return n>0 && (uint32_t)n<sizeof(temporary) &&
        bk_file_write_all(temporary,&request,sizeof(request)) &&
        bk_file_rename(temporary,BK_LAN_REQUEST_PATH);
}
#endif

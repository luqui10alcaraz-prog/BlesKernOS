#ifndef BLESKERNOS_LAN_H
#define BLESKERNOS_LAN_H
#include "bleskernos_lan_protocol.h"

#define BK_LAN_CONFIG_PATH "/SYSTEM/USER/CONFIG/LAN.INI"
#define BK_LAN_SNAPSHOT_PATH "/TEMP/LAN-PEERS.DAT"
#define BK_LAN_SNAPSHOT_TEMP "/TEMP/LAN-PEERS.NEW"
#define BK_LAN_SNAPSHOT_VERSION 1U
#define BK_LAN_REQUEST_PATH "/TEMP/LAN-REQUEST.DAT"
#define BK_LAN_REQUEST_VERSION 1U
#define BK_LAN_SERVICE_FILES 1U
#define BK_LAN_FILES_STATUS_PATH "/TEMP/LANFILES.STATUS"
#define BK_LAN_FILES_STATUS_VERSION 2U
typedef struct {
    uint32_t version,size,publisher_pid,active_connections;
} bk_lan_files_status_t;

/* Versioned local snapshot; readers must validate version, size and count.
 * The service atomically replaces the snapshot when the peer set changes. */
typedef struct {
    uint32_t version, size, publisher_pid, count;
    bk_lan_identity_t peers[BK_LAN_PEERS_MAX];
} bk_lan_snapshot_t;

/* A zero address requests a broadcast refresh; any other address must be on
 * the active subnet. A client writes a temporary file then renames it here. */
typedef struct {
    uint32_t version, size, client_pid, nonce;
    uint8_t address[4];
} bk_lan_request_t;

#endif

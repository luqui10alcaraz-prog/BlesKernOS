#ifndef BLESKERNOS_VFS_PROVIDER_H
#define BLESKERNOS_VFS_PROVIDER_H
/* Private service ABI. Ordinary applications use the file API instead. */
#ifndef TYPES_H
#include "bleskernos_api.h"
#endif
#define BK_VFS_PROVIDER_PATH "/SYSTEM/SERVICES/LANMOUNT.BEX"
#define VFS_REMOTE_PATH_MAX 260U
#define VFS_REMOTE_DATA_MAX 4096U
/* BKFS transport requests. Input path is relative; path2 is the share name.
 * The first four data bytes hold the server IPv4 address. LIST uses offset as
 * an entry index; READ uses offset and flags as the requested byte count.
 * PROBE returns one flags byte, LIST returns zero or one bk_file_entry_t,
 * STAT returns one bk_file_entry_t, and READ returns bytes in data. RENAME
 * carries its NUL-terminated destination after the IPv4 address; mutations
 * return no data. Transport errors are not safe to retry blindly. */
#define BK_VFS_REMOTE_PROBE 1U
#define BK_VFS_REMOTE_LIST 2U
#define BK_VFS_REMOTE_READ 3U
#define BK_VFS_REMOTE_MKDIR 4U
#define BK_VFS_REMOTE_REMOVE 5U
#define BK_VFS_REMOTE_RENAME 6U
#define BK_VFS_REMOTE_STAT 7U
typedef struct {
    uint64_t cookie;
    uint32_t operation, process_id, thread_id, mount_id;
    uint32_t flags, offset, length;
    int32_t result;
    char path[VFS_REMOTE_PATH_MAX], path2[VFS_REMOTE_PATH_MAX];
    uint8_t data[VFS_REMOTE_DATA_MAX];
} vfs_remote_message_t;
bool bk_vfs_provider_register(void);
void bk_vfs_provider_unregister(void);
bool bk_vfs_provider_take(vfs_remote_message_t *out);
bool bk_vfs_provider_reply(const vfs_remote_message_t *reply);
void bk_vfs_provider_wait(uint32_t timeout_ticks);
#endif

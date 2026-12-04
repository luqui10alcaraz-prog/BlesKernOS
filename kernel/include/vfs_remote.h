#ifndef VFS_REMOTE_H
#define VFS_REMOTE_H
#include "types.h"
#include "../../sdk/include/bleskernos_vfs_provider.h"

/* Kernel/provider transport, not a network protocol or public application ABI.
 * All fields are values; no process address is ever sent to the provider. */
#define VFS_REMOTE_SLOTS 8U
/* Internal entry points accept kernel buffers only. */
bool vfs_remote_register(void);
void vfs_remote_unregister(void);
bool vfs_remote_take(vfs_remote_message_t *out);
bool vfs_remote_reply(const vfs_remote_message_t *reply);
bool vfs_remote_requeue(uint64_t cookie);
void vfs_remote_wait(uint32_t timeout_ticks);
void vfs_remote_process_cleanup(uint32_t process_id);
/* message is kernel-owned. False means transport failure/unknown outcome,
 * never permission to retry a mutating operation automatically. */
bool vfs_remote_call(vfs_remote_message_t *message,uint32_t timeout_ticks);
int32_t bk_network_share_probe(const uint8_t ip[4],const char *share,uint32_t *flags);
#endif

#ifndef VFS_NETWORK_H
#define VFS_NETWORK_H
#include "vfs.h"
/* All operations run with KDOMAIN_VFS held; remote calls temporarily drop it. */
bool vfs_network_contains(const char *full);
bool vfs_network_stat(const char *full,vfs_dir_entry_t *out);
bool vfs_network_list(const char *full,vfs_dir_entry_t *entries,uint32_t capacity,uint32_t *count);
int vfs_network_pin(const char *full);
void vfs_network_unpin(uint32_t slot);
int vfs_network_read(const char *full,uint32_t offset,void *buffer,uint32_t length);
int32_t vfs_network_mount(uint32_t slot,const uint8_t ip[4],const char *share);
int32_t vfs_network_unmount(uint32_t slot);
int32_t bk_network_mount(uint32_t slot,const uint8_t ip[4],const char *share);
int32_t bk_network_unmount(uint32_t slot);
#endif

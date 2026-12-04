#ifndef LANMOUNT_BACKEND_H
#define LANMOUNT_BACKEND_H
#include <bleskernos_vfs_provider.h>
#include <bleskernos_lan_files_client.h>
/* Executes exactly one request against the real BKFS server. */
void lanmount_execute(vfs_remote_message_t *m,bk_lan_files_client_t *client);
#endif

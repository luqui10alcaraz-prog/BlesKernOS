#include <bleskernos_lan_client.h>

/* Compile against only the public SDK headers, as future GUI clients will. */
bool lan_client_example(bk_lan_snapshot_t *snapshot, const uint8_t address[4]) {
    return bk_lan_snapshot_read(snapshot) && bk_lan_request_discovery(address,bk_sys_uptime_ms());
}

#ifndef BLESKERNOS_NET_COUNTERS_H
#define BLESKERNOS_NET_COUNTERS_H
#include <stdint.h>
/* Counters wrap modulo 2^32. Byte totals include Ethernet frame headers.
 * Driver hardware error counters and link speed are not reported here. */
typedef struct {
    uint32_t rx_bytes, tx_bytes, tx_failed, rx_dropped, link_known;
} bk_net_counters_t;
#endif
